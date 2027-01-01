// Run with assertions and the release Kotlin classes, Kotlin stdlib and android.jar.
import io.prism.pocket.*;
import java.io.ByteArrayInputStream;
import java.nio.charset.StandardCharsets;
import java.util.*;
import java.util.zip.ZipInputStream;

class PocketExchange {
    public static void main(String[] args) throws Exception {
        var scope = new SyncPaths("Phone/Notes\nMath");
        assert scope.traverse("Phone") && !scope.includes("Phone");
        assert scope.includes("Phone/Notes/item") && !scope.includes("Phone/Notes-old/item");
        assert scope.includes("Math") && !scope.traverse("Other");
        assert new SyncPaths("").includes("All/files");

        var sheet = new SheetData("Data", new HashMap<>());
        var book = new SheetWorkbook(List.of(sheet));
        var percent = new CellStyle(true, false, 0xfffff3a8, 10);
        sheet.getCells().put("A1", new SheetCell("=1/3", percent));
        sheet.getCells().put("A2", new SheetCell("TRUE", new CellStyle()));
        sheet.getCells().put("A3", new SheetCell("61", new CellStyle(false, false, null, 14)));
        var eval = new FormulaEvaluator(book);
        assert eval.formatted(sheet,"A1").equals("33.33%");
        assert eval.formatted(sheet,"A3").equals("1900-03-01");
        var parts = new HashMap<String,String>();
        try (var zip = new ZipInputStream(new ByteArrayInputStream(SheetEngine.INSTANCE.writeXlsx(book)))) {
            for (var e = zip.getNextEntry(); e != null; e = zip.getNextEntry())
                parts.put(e.getName(), new String(zip.readAllBytes(), StandardCharsets.UTF_8));
        }
        var styles = parts.get("xl/styles.xml");
        var data = parts.get("xl/worksheets/sheet1.xml");
        assert styles.contains("numFmtId=\"10\"") && styles.contains("rgb=\"FFFFF3A8\"");
        assert data.contains("<v>0.3333333333333333</v>") && data.contains("t=\"b\"><v>1</v>");
        assert SheetRefs.INSTANCE.parse("XFE1") == null;
        if (args.length == 3) {
            var doc = DocxEngine.INSTANCE.parse(java.nio.file.Files.readAllBytes(java.nio.file.Path.of(args[0])));
            assert doc.getParagraphs().get(0).getText().equals("A & B");
            var wb = SheetEngine.INSTANCE.parseXlsx(java.nio.file.Files.readAllBytes(java.nio.file.Path.of(args[1]))).getFirst();
            assert wb.getSheets().get(0).getCells().get("B2").getInput().equals("=SUM(A1:A2)");
            java.nio.file.Files.write(java.nio.file.Path.of(args[0]+".odt"), OpenDocumentWriter.INSTANCE.document(doc));
            java.nio.file.Files.write(java.nio.file.Path.of(args[1]+".ods"), OpenDocumentWriter.INSTANCE.workbook(wb));
            var slides = OpenDocument.INSTANCE.slides(java.nio.file.Files.readAllBytes(java.nio.file.Path.of(args[2])));
            assert slides.equals(List.of("Opening"));
        }
        System.out.println("Pocket path selection and XLSX cache, formats and bounds passed");
    }
}
