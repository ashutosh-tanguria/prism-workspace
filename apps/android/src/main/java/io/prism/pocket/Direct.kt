package io.prism.pocket

import java.io.*
import java.net.*
import java.security.MessageDigest
import java.security.cert.X509Certificate
import javax.net.ssl.*

/** Per-invitation trust store. Never changes process-wide TLS defaults. */
private class Invitation(val pin:String): X509TrustManager {
    override fun getAcceptedIssuers() = emptyArray<X509Certificate>()
    override fun checkClientTrusted(c:Array<X509Certificate>,auth:String):Unit = error("Client certificates unavailable")
    override fun checkServerTrusted(c:Array<X509Certificate>,auth:String) {
        val digest = MessageDigest.getInstance("SHA-256").digest(c.first().encoded)
        if (digest.joinToString("") { "%02x".format(it) } != pin)
            throw java.security.cert.CertificateException("Certificate mismatch")
    }
}
class Direct {
    @Volatile private var socket:Socket? = null
    @Volatile var cancelled = false
        private set

    fun cancel() {
        cancelled = true
        socket?.close()
    }
    fun join(code:String,folder:File,sending:Boolean,name:String,size:Long,source:()->InputStream,report:(String)->Unit):File? {
        val fields=code.trim().split('|')
        require(fields.size==5 && fields[0]=="PR1" && fields[3].matches(Regex("[a-f0-9]{48}")))
        require(fields[4]==if(sending) "R" else "S"){"Choose the matching direction"}
        val (ip,port)=fields[1].split(':')
        require(ip.matches(Regex("[0-9]{1,3}(\\.[0-9]{1,3}){3}")))
        val addr=InetAddress.getByName(ip)
        require(addr.isSiteLocalAddress || addr.isLoopbackAddress)
        val ctx=SSLContext.getInstance("TLSv1.3")
        ctx.init(null,arrayOf(Invitation(fields[2])),null)
        val tcp=Socket()
        socket=tcp
        tcp.use {
            if (cancelled) throw InterruptedIOException()
            tcp.connect(InetSocketAddress(addr,port.toInt()),8000)
            val tls=ctx.socketFactory.createSocket(tcp,ip,port.toInt(),true) as SSLSocket
            tls.enabledProtocols=arrayOf("TLSv1.3")
            tls.soTimeout=120000
            tls.startHandshake()
            val input=DataInputStream(BufferedInputStream(tls.inputStream))
            val output=DataOutputStream(BufferedOutputStream(tls.outputStream))
            output.writeBytes(fields[3]);output.flush()
            report("Compare " + ((input.readInt().toLong() and 0xffffffffL)%1000000).toString().padStart(6,'0')+" on desktop")
            require(input.readByte().toInt()==89)
            tls.soTimeout=30000
            val hash=MessageDigest.getInstance("SHA-256")
            fun pump(from:InputStream,to:OutputStream,total:Long){
                val buf=ByteArray(65536)
                var left=total
                var last=0L
                while(left>0){
                    val n=from.read(buf,0,minOf(left,buf.size.toLong()).toInt())
                    if(n<=0)throw EOFException()
                    hash.update(buf,0,n);to.write(buf,0,n);left-=n
                    if(System.nanoTime()-last>250000000){report("Direct LAN • ${100*(total-left)/total}%");last=System.nanoTime()}
                }
            }
            if(sending){
                val bytes=name.toByteArray()
                require(bytes.size in 1..255 && size>=0){"File length unavailable"}
                output.writeLong(size);output.writeByte(bytes.size);output.write(bytes)
                source().use { pump(it,output,size) }
                output.write(hash.digest());output.flush()
                require(input.read()==75)
                return null
            }
            val total=input.readLong()
            require(total in 0..(16L shl 30))
            val filename=String(ByteArray(input.readUnsignedByte()).also{input.readFully(it)},Charsets.UTF_8)
            require(filename.isNotEmpty() && !filename.startsWith('.') && filename.none{it=='/'||it=='\\'||it.isISOControl()})
            folder.mkdirs()
            val tmp=File.createTempFile("prism", ".part",folder)
            val dest=File(folder,filename)
            try{
                tmp.outputStream().use { pump(input,it,total);it.fd.sync() }
                val expected=ByteArray(32);input.readFully(expected)
                require(hash.digest().contentEquals(expected))
                // Android can reject hard links in app storage. Only this process writes
                // Incoming, and all sessions share this lock. Never replace a prior file.
                synchronized(Direct::class.java) {
                    if (cancelled) throw InterruptedIOException()
                    if (dest.exists()) throw java.nio.file.FileAlreadyExistsException(filename)
                    java.nio.file.Files.move(tmp.toPath(), dest.toPath())
                }
                output.writeByte(75);output.flush()
                return dest
            }finally{tmp.delete()}
        }
    }
}
