package io.prism.pocket

import android.content.Context
import com.tom_roush.pdfbox.android.PDFBoxResourceLoader
import com.tom_roush.pdfbox.pdmodel.PDDocument
import com.tom_roush.pdfbox.pdmodel.encryption.AccessPermission
import com.tom_roush.pdfbox.pdmodel.encryption.StandardProtectionPolicy
import com.tom_roush.pdfbox.pdmodel.interactive.form.*
import java.io.ByteArrayOutputStream

internal data class FormInput(val name: String, val value: String, val choices: List<String> = emptyList())
internal data class PdfInput(val plain: ByteArray, val protected: Boolean, val fields: List<FormInput>,
                             val hasForm: Boolean, val complexCatalog: Boolean)

/** Preserve form objects by editing the original PDF, outside the page assembler. */
internal object PdfExchange {
    fun read(context: Context, bytes: ByteArray, password: String?): PdfInput {
        PDFBoxResourceLoader.init(context.applicationContext)
        return PDDocument.load(bytes, password.orEmpty()).use { doc ->
            require(doc.signatureDictionaries.isEmpty()) { "Signed document. Use the reader to preserve its signatures." }
            val protected = doc.isEncrypted
            require(!protected || doc.currentAccessPermission.isOwnerPermission) {
                "Owner password required to edit this file"
            }
            val catalog = doc.documentCatalog
            val form = catalog.acroForm
            require(form?.hasXFA() != true) { "XFA form requires a compatible viewer. Original preserved." }
            val inputs = mutableListOf<FormInput>()
            form?.fieldTree?.forEach { field ->
                if (field.isReadOnly) return@forEach
                val name = field.fullyQualifiedName ?: return@forEach
                val options = when (field) {
                    is PDTextField -> if (field.isPassword) return@forEach else emptyList()
                    is PDCheckBox -> listOf("Off", field.onValue)
                    is PDRadioButton -> field.onValues.toList()
                    is PDChoice -> if (field.isMultiSelect) return@forEach else field.optionsExportValues
                    else -> return@forEach
                }
                require(inputs.size < 500) { "Too many form fields" }
                inputs.add(FormInput(name, field.valueAsString.orEmpty(), options))
            }
            val complex = listOf("Names", "Dests", "OCProperties", "StructTreeRoot", "PageLabels", "Metadata", "AF")
                .any { catalog.cosObject.containsKey(it) }
            val plain = if (protected) {
                doc.isAllSecurityToBeRemoved = true
                serialize(doc)
            } else bytes
            PdfInput(plain, protected, inputs, form != null, complex)
        }
    }

    fun fill(source: ByteArray, changes: Map<String, String>): ByteArray =
        PDDocument.load(source).use { doc ->
            val form = requireNotNull(doc.documentCatalog.acroForm)
            changes.forEach { (name, value) ->
                val field = requireNotNull(form.getField(name))
                require(!field.isReadOnly)
                field.setValue(value)
            }
            serialize(doc)
        }

    fun protect(bytes: ByteArray, user: String, owner: String): ByteArray {
        require(user.isNotEmpty() && listOf(user, owner).all { it.toByteArray().size <= 127 && it.none(Char::isISOControl) }) {
            "Enter an opening password of 1–127 UTF-8 bytes without control characters"
        }
        return PDDocument.load(bytes).use { doc ->
            val policy = StandardProtectionPolicy(owner.ifEmpty { user }, user, AccessPermission())
            policy.encryptionKeyLength = 256
            policy.isPreferAES = true
            doc.protect(policy)
            serialize(doc)
        }
    }

    private fun serialize(doc: PDDocument): ByteArray = ByteArrayOutputStream().use { out ->
        doc.save(out)
        out.toByteArray()
    }
}
