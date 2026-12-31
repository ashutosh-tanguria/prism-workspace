package io.prism.pocket

import android.content.SharedPreferences
import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import android.util.Base64
import java.security.KeyStore
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec

/** Called under Wireless.lock. The public certificate pin identifies the local library. */
internal class PairingVault(private val config: SharedPreferences) {
    private val alias = "io.prism.pocket.wireless.v1"
    private val keyStore get() = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }
    val pin: String get() = config.getString("libraryPin",null)
        ?: config.getString("peer",null)?.split('|')?.getOrNull(2).orEmpty()

    private fun key(create:Boolean): SecretKey {
        (keyStore.getKey(alias,null) as? SecretKey)?.let { return it }
        check(create) { "Pairing key unavailable. Reconnect your desktop." }
        val generator = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES,"AndroidKeyStore")
        generator.init(KeyGenParameterSpec.Builder(alias,
            KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT)
            .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
            .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
            .setKeySize(256).build())
        return generator.generateKey()
    }

    private fun open(pin:String, sealed:String): Pair<String,String> {
        val data = Base64.decode(sealed,Base64.NO_WRAP)
        require(data.size>28)
        val cipher = Cipher.getInstance("AES/GCM/NoPadding")
        cipher.init(Cipher.DECRYPT_MODE,key(false),GCMParameterSpec(128,data,0,12))
        cipher.updateAAD(pin.toByteArray())
        val raw = cipher.doFinal(data,12,data.size-12)
        return try {
            val content=raw.toString(Charsets.UTF_8)
            content.substringBefore('|') to content.substringAfter('|')
        } finally { raw.fill(0) }
    }

    fun save(peer:String,client:String) {
        val pin=peer.split('|')[2]
        require(pin.matches(Regex("[a-f0-9]{64}")) && client.matches(Regex("[a-f0-9]{64}")))
        val cipher=Cipher.getInstance("AES/GCM/NoPadding")
        cipher.init(Cipher.ENCRYPT_MODE,key(true))
        require(cipher.iv.size==12)
        cipher.updateAAD(pin.toByteArray())
        val raw="$client|$peer".toByteArray()
        val encrypted=try { cipher.doFinal(raw) } finally { raw.fill(0) }
        val sealed=Base64.encodeToString(cipher.iv+encrypted,Base64.NO_WRAP)
        check(open(pin,sealed)==(client to peer))
        check(config.edit().putString("libraryPin",pin).putString("pairingV1",sealed)
            .remove("client").remove("peer").commit()) { "Could not save pairing" }
    }

    fun read(): Pair<String,String> {
        config.getString("pairingV1",null)?.let { return open(pin,it) }
        val peer=requireNotNull(config.getString("peer",null))
        val client=requireNotNull(config.getString("client",null))
        save(peer,client)
        return client to peer
    }

    fun clearKey() = keyStore.deleteEntry(alias)
}
