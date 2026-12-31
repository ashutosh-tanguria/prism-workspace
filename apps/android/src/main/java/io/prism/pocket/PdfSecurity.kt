package io.prism.pocket

import java.security.MessageDigest
import javax.crypto.Cipher
import javax.crypto.spec.IvParameterSpec
import javax.crypto.spec.SecretKeySpec

/**
 * PDF Standard Security Handler (R2/R3 RC4-40/128 and R4 AESV2 decryption).
 * Trusted primitives come from the platform JCA. PRISM only writes R3
 * password-protected files (widely readable) and never invents cryptography.
 */
internal class PdfSecurity private constructor(
    val fileKey: ByteArray,
    val revision: Int,
    val keyLength: Int,
    val o: ByteArray,
    val u: ByteArray,
    val permissions: Int,
    val encryptMetadata: Boolean,
    val useAes: Boolean
) {
    val encryptDictBody: String
        get() = if (useAes) {
            "<< /Filter /Standard /V 4 /R 4 /Length 128 /P $permissions " +
                "/CF << /StdCF << /CFM /AESV2 /AuthEvent /DocOpen /Length 16 >> >> " +
                "/StmF /StdCF /StrF /StdCF /O <${PdfBytes.hex(o)}> /U <${PdfBytes.hex(u)}> >>"
        } else {
            "<< /Filter /Standard /V ${if (revision >= 3) 2 else 1} /R $revision " +
                "/Length $keyLength /P $permissions /O <${PdfBytes.hex(o)}> /U <${PdfBytes.hex(u)}> >>"
        }

    fun encrypt(data: ByteArray, objNum: Int, gen: Int = 0): ByteArray {
        if (useAes) {
            val cipher = Cipher.getInstance("AES/CBC/PKCS5Padding")
            val iv = ByteArray(16).also { java.security.SecureRandom().nextBytes(it) }
            cipher.init(Cipher.ENCRYPT_MODE, SecretKeySpec(objectKey(objNum, gen, true), "AES"),
                IvParameterSpec(iv))
            return iv + cipher.doFinal(data)
        }
        return rc4(objectKey(objNum, gen, false), data)
    }

    fun decrypt(data: ByteArray, objNum: Int, gen: Int = 0): ByteArray {
        if (useAes) {
            if (data.size < 16) return data
            val iv = data.copyOfRange(0, 16)
            val body = data.copyOfRange(16, data.size)
            val cipher = Cipher.getInstance("AES/CBC/PKCS5Padding")
            cipher.init(Cipher.DECRYPT_MODE, SecretKeySpec(objectKey(objNum, gen, true), "AES"),
                IvParameterSpec(iv))
            return runCatching { cipher.doFinal(body) }.getOrElse { body }
        }
        return rc4(objectKey(objNum, gen, false), data)
    }

    private fun objectKey(objNum: Int, gen: Int, aes: Boolean): ByteArray {
        val md = MessageDigest.getInstance("MD5")
        md.update(fileKey)
        md.update((objNum and 255).toByte())
        md.update((objNum shr 8 and 255).toByte())
        md.update((objNum shr 16 and 255).toByte())
        md.update((gen and 255).toByte())
        md.update((gen shr 8 and 255).toByte())
        if (aes) md.update(byteArrayOf(0x73, 0x41, 0x6C, 0x54)) // "sAlT"
        val digest = md.digest()
        val keyBytes = if (revision <= 2) 5 else (keyLength / 8).coerceIn(5, 16)
        return digest.copyOf(minOf(keyBytes + 5, 16))
    }

    companion object {
        private val PADDING = intArrayOf(
            0x28, 0xBF, 0x4E, 0x5E, 0x4E, 0x75, 0x8A, 0x41, 0x64, 0x00, 0x4E, 0x56, 0xFF, 0xFA, 0x01, 0x08,
            0x2E, 0x2E, 0x00, 0xB6, 0xD0, 0x68, 0x3E, 0x80, 0x2F, 0x0C, 0xA9, 0xFE, 0x64, 0x53, 0x69, 0x7A
        ).map { it.toByte() }.toByteArray()

        private fun pad(password: String): ByteArray {
            val raw = password.toByteArray(Charsets.ISO_8859_1)
            val out = ByteArray(32)
            val n = minOf(raw.size, 32)
            System.arraycopy(raw, 0, out, 0, n)
            if (n < 32) System.arraycopy(PADDING, 0, out, n, 32 - n)
            return out
        }

        private fun md5(vararg parts: ByteArray): ByteArray {
            val md = MessageDigest.getInstance("MD5")
            for (p in parts) md.update(p)
            return md.digest()
        }

        private fun xor(key: ByteArray, v: Int): ByteArray =
            ByteArray(key.size) { (key[it].toInt() xor v).toByte() }

        private fun rc4(key: ByteArray, data: ByteArray): ByteArray {
            val s = IntArray(256) { it }
            var j = 0
            for (i in 0 until 256) {
                j = (j + s[i] + (key[i % key.size].toInt() and 255)) and 255
                val t = s[i]; s[i] = s[j]; s[j] = t
            }
            val out = ByteArray(data.size)
            var a = 0; var b = 0
            for (i in data.indices) {
                a = (a + 1) and 255
                b = (b + s[a]) and 255
                val t = s[a]; s[a] = s[b]; s[b] = t
                val k = s[(s[a] + s[b]) and 255]
                out[i] = (data[i].toInt() xor k).toByte()
            }
            return out
        }

        private fun pBytes(permissions: Int): ByteArray = byteArrayOf(
            (permissions and 255).toByte(), (permissions shr 8 and 255).toByte(),
            (permissions shr 16 and 255).toByte(), (permissions shr 24 and 255).toByte()
        )

        private fun deriveFileKey(user: String, o: ByteArray, permissions: Int, id0: ByteArray,
                                  revision: Int, keyBytes: Int, encryptMetadata: Boolean): ByteArray {
            val extra = if (revision >= 4 && !encryptMetadata)
                byteArrayOf(-1, -1, -1, -1) else ByteArray(0)
            var key = md5(pad(user), o, pBytes(permissions), id0, extra)
            if (revision >= 3) {
                repeat(50) { key = md5(key.copyOf(keyBytes)) }
            }
            return key.copyOf(minOf(keyBytes, 16))
        }

        private fun computeU(fileKey: ByteArray, id0: ByteArray, revision: Int): ByteArray {
            var u = md5(PADDING, id0)
            if (revision >= 3) {
                u = rc4(fileKey, u)
                for (i in 1..19) u = rc4(xor(fileKey, i), u)
                val full = ByteArray(32)
                System.arraycopy(u, 0, full, 0, 16)
                System.arraycopy(PADDING, 0, full, 16, 16)
                return full
            }
            val full = ByteArray(32)
            System.arraycopy(rc4(fileKey, PADDING), 0, full, 0, 32)
            return full
        }

        private fun computeO(owner: String, user: String, revision: Int, keyBytes: Int): ByteArray {
            val paddedOwner = pad(owner)
            var ownerKey = md5(paddedOwner)
            if (revision >= 3) repeat(50) { ownerKey = md5(ownerKey) }
            val shortKey = ownerKey.copyOf(minOf(keyBytes, 16))
            var o = rc4(shortKey, pad(user))
            if (revision >= 3) {
                for (i in 1..19) o = rc4(xor(shortKey, i), o)
            }
            return o
        }

        fun create(userPassword: String, ownerPassword: String, id0: ByteArray,
                   permissions: Int = -4, revision: Int = 3, keyLength: Int = 128): PdfSecurity {
            val user = userPassword
            val owner = ownerPassword.ifEmpty { user }
            require(keyLength in 40..128 && keyLength % 8 == 0) { "Unsupported encryption key length" }
            val keyBytes = if (revision <= 2) 5 else keyLength / 8
            val o = computeO(owner, user, revision, keyBytes)
            val key = deriveFileKey(user, o, permissions, id0, revision, keyBytes, true)
            val u = computeU(key, id0, revision)
            return PdfSecurity(key, revision, if (revision <= 2) 40 else keyLength,
                o, u, permissions, true, false)
        }

        /** Verify a password against an existing encryption dictionary. */
        fun open(encrypt: Map<String, PdfObj>, id0: ByteArray, password: String?): PdfSecurity {
            val filter = (encrypt["Filter"] as? PdfName)?.name
            require(filter == null || filter == "Standard") { "Unsupported PDF security handler" }
            val revision = (encrypt["R"] as? PdfNumber)?.int ?: 2
            require(revision in 2..4) { "Unsupported PDF encryption revision $revision" }
            val v = (encrypt["V"] as? PdfNumber)?.int ?: 1
            val length = (encrypt["Length"] as? PdfNumber)?.int ?: 40
            val keyBytes = if (revision <= 2) 5 else (length / 8).coerceIn(5, 16)
            val p = (encrypt["P"] as? PdfNumber)?.int ?: -4
            val oBytes = (encrypt["O"] as? PdfString)?.bytes ?: error("Missing PDF owner key")
            val uBytes = (encrypt["U"] as? PdfString)?.bytes ?: error("Missing PDF user key")
            val encryptMetadata = (encrypt["EncryptMetadata"] as? PdfBool)?.value ?: true
            var useAes = false
            if (v >= 4) {
                val cf = (encrypt["CF"] as? PdfDict)?.map
                val stmF = (encrypt["StmF"] as? PdfName)?.name ?: "Identity"
                val cfm = ((cf?.get(stmF) as? PdfDict)?.map?.get("CFM") as? PdfName)?.name
                useAes = cfm == "AESV2"
                if (cfm != null && cfm != "V2" && cfm != "AESV2" && cfm != "Identity")
                    throw IllegalArgumentException("Unsupported PDF cipher $cfm")
            }

            fun verifyCandidate(candidate: String): PdfSecurity? {
                val key = deriveFileKey(candidate, oBytes, p, id0, revision, keyBytes, encryptMetadata)
                val computed = computeU(key, id0, revision)
                val expected = uBytes.copyOf(minOf(16, uBytes.size))
                if (computed.copyOf(expected.size).contentEquals(expected)) {
                    return PdfSecurity(key, revision, if (revision <= 2) 40 else length,
                        oBytes, uBytes, p, encryptMetadata, useAes)
                }
                return null
            }

            val attempts = LinkedHashSet<String>()
            attempts.add(password.orEmpty())
            if (!password.isNullOrEmpty()) attempts.add("")
            for (candidate in attempts) {
                verifyCandidate(candidate)?.let { return it }
            }
            if (!password.isNullOrEmpty()) {
                var ownerKey = md5(pad(password))
                if (revision >= 3) repeat(50) { ownerKey = md5(ownerKey) }
                val shortKey = ownerKey.copyOf(keyBytes)
                var paddedUser = oBytes.copyOf()
                if (revision >= 3) {
                    for (i in 19 downTo 1) paddedUser = rc4(xor(shortKey, i), paddedUser)
                    paddedUser = rc4(shortKey, paddedUser)
                } else {
                    paddedUser = rc4(shortKey, paddedUser)
                }
                // The recovered bytes are the padded user password; ISO-8859-1 round-trips
                // every byte, so padding the recovered string reproduces the same 32 bytes.
                val user = String(paddedUser, Charsets.ISO_8859_1)
                verifyCandidate(user)?.let { return it }
            }
            throw IllegalArgumentException("PDF password does not match")
        }
    }
}

internal object PdfBytes {
    fun hex(bytes: ByteArray): String = bytes.joinToString("") { "%02x".format(it) }
    fun unhex(s: String): ByteArray {
        val clean = s.filter { !it.isWhitespace() }
        val out = ByteArray((clean.length + 1) / 2)
        var i = 0
        while (i < clean.length) {
            val hi = Character.digit(clean[i], 16)
            val lo = if (i + 1 < clean.length) Character.digit(clean[i + 1], 16) else 0
            require(hi >= 0 && lo >= 0) { "Invalid hex string" }
            out[i / 2] = ((hi shl 4) or lo).toByte()
            i += 2
        }
        return out
    }

    fun colorComponents(color: Int): Triple<Float, Float, Float> = Triple(
        ((color shr 16 and 255) / 255f), ((color shr 8 and 255) / 255f), ((color and 255) / 255f))

    fun number(v: Float): String {
        if (!v.isFinite()) return "0"
        val s = String.format(java.util.Locale.US, "%.4f", v)
        val trimmed = s.trimEnd('0').trimEnd('.')
        return if (trimmed == "-0" || trimmed.isEmpty()) "0" else trimmed
    }

    fun winAnsi(text: String): ByteArray {
        val out = java.io.ByteArrayOutputStream(text.length)
        for (ch in text) {
            val c = ch.code
            val b = when (c) {
                in 0x20..0x7E, in 0xA0..0xFF -> c
                0x20AC -> 0x80
                0x201A -> 0x82
                0x0192 -> 0x83
                0x201E -> 0x84
                0x2026 -> 0x85
                0x2020 -> 0x86
                0x2021 -> 0x87
                0x02C6 -> 0x88
                0x2030 -> 0x89
                0x0160 -> 0x8A
                0x2039 -> 0x8B
                0x0152 -> 0x8C
                0x017D -> 0x8E
                0x2018 -> 0x91
                0x2019 -> 0x92
                0x201C -> 0x93
                0x201D -> 0x94
                0x2022 -> 0x95
                0x2013 -> 0x96
                0x2014 -> 0x97
                0x02DC -> 0x98
                0x2122 -> 0x99
                0x0161 -> 0x9A
                0x203A -> 0x9B
                0x0153 -> 0x9C
                0x017E -> 0x9E
                0x0178 -> 0x9F
                0x0A -> 0x0A
                0x09 -> 0x09
                else -> '?'.code
            }
            out.write(b)
        }
        return out.toByteArray()
    }

    fun utf16Hex(text: String): String {
        val out = java.io.ByteArrayOutputStream()
        out.write(0xFE); out.write(0xFF)
        for (ch in text) {
            out.write(ch.code shr 8); out.write(ch.code and 255)
        }
        return hex(out.toByteArray())
    }
}
