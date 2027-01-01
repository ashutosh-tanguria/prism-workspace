package io.prism.pocket

import android.content.Context
import com.tom_roush.pdfbox.android.PDFBoxResourceLoader
import com.tom_roush.pdfbox.pdmodel.PDDocument
import com.tom_roush.pdfbox.text.PDFTextStripper
import kotlinx.coroutines.Job
import kotlinx.coroutines.ensureActive
import java.io.File

/** Read only local files. Never retain extracted text or ask for a password during search. */
internal object DocumentSearch {
    data class Match(val detail: String, val page: Int = 0)

    fun find(context: Context, file: File, query: String, job: Job): Match? {
        if (file.length() !in 1L..(16L shl 20)) return null
        fun String.matchesQuery() = contains(query,ignoreCase=true)
        fun bytes() = file.inputStream().use { DocumentImaging.readBounded(it,16 shl 20) }
        when (file.extension.lowercase()) {
            "pdf" -> {
                PDFBoxResourceLoader.init(context.applicationContext)
                PDDocument.load(bytes()).use { doc ->
                    if (doc.isEncrypted || !doc.currentAccessPermission.canExtractContent()) return null
                    val reader = PDFTextStripper()
                    repeat(minOf(200,doc.numberOfPages)) { page ->
                        job.ensureActive()
                        reader.startPage = page+1
                        reader.endPage = page+1
                        if (reader.getText(doc).matchesQuery()) return Match("PDF · page ${page+1}",page)
                    }
                }
            }
            "pptx" -> {
                val deck = SlideDeck(bytes().inputStream())
                repeat(deck.count) { slide ->
                    job.ensureActive()
                    if (deck.text(slide).matchesQuery()) return Match("Presentation · slide ${slide+1}",slide)
                }
            }
            "ppt", "odp" -> {
                val deck = if (file.extension.equals("odp",true)) TextDeck(OpenDocument.slides(bytes()))
                    else TextDeck(bytes().inputStream())
                repeat(deck.count) { slide ->
                    job.ensureActive()
                    if (deck.text(slide).matchesQuery()) return Match("Presentation · slide ${slide+1}",slide)
                }
            }
            "docx", "odt" -> DocxEngine.parse(bytes()).paragraphs.forEachIndexed { index,p ->
                if (p.text.matchesQuery()) return Match("Document · paragraph ${index+1}")
            }
            "xlsx", "ods" -> SheetEngine.parseXlsx(bytes()).first.sheets.forEach { sheet ->
                job.ensureActive()
                sheet.cells.forEach { (ref,cell) ->
                    if (cell.input.matchesQuery()) return Match("${sheet.name} · $ref")
                }
            }
        }
        return null
    }
}
