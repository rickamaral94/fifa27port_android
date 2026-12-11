package io.github.rickamaral94.fc27;

import android.app.ActivityManager;
import android.content.Context;
import android.content.pm.PackageInfo;
import android.net.Uri;
import android.os.Build;
import android.os.StatFs;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileWriter;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.Arrays;
import java.util.Date;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

/**
 * O log próprio (fc27.log, com os marcos) e o pacote "Exportar diagnóstico": um .zip com o resumo do aparelho, da build identificada, o relatório da
 * recompilação e os logs do app e do runtime, cada texto passado pelo fc27_redact (sem chaves, sem caminhos do armazenamento do usuário, sem e-mails).
 */
final class Diag {
    private Diag() {}

    static File root(Context c) { return new File(c.getExternalFilesDir(null), "fc27"); }
    static File logFile(Context c) { return new File(root(c), "fc27.log"); }

    /** Registra um marco ou evento no fc27.log (o diagnóstico leva o arquivo; a UI mostra o último marco). */
    static synchronized void log(Context c, String what) {
        File f = logFile(c);
        //noinspection ResultOfMethodCallIgnored
        f.getParentFile().mkdirs();
        if (f.length() > 4 << 20) { File old = new File(f.getPath() + ".1"); old.delete(); f.renameTo(old); }
        String ts = new SimpleDateFormat("yyyy-MM-dd HH:mm:ss.SSS", Locale.ROOT).format(new Date());
        try (FileWriter w = new FileWriter(f, true)) { w.write(ts + " " + what + "\n"); } catch (IOException ignored) {}
    }

    static String lastMilestone(Context c) {
        String last = "";
        try (BufferedReader r = new BufferedReader(new InputStreamReader(new FileInputStream(logFile(c)), StandardCharsets.UTF_8))) {
            for (String l; (l = r.readLine()) != null; ) if (l.contains("[marco]")) last = l;
        } catch (IOException ignored) {}
        return last;
    }

    static String readText(File f) {
        if (!f.isFile()) return "";
        try (InputStream in = new FileInputStream(f)) { return new String(readAll(in), StandardCharsets.UTF_8); } catch (IOException e) { return ""; }
    }

    static String summary(Context c, String identTsv) {
        StringBuilder b = new StringBuilder();
        b.append("FC 27 Amaral — diagnóstico\n");
        try {
            PackageInfo pi = c.getPackageManager().getPackageInfo(c.getPackageName(), 0);
            b.append("app\t").append(pi.packageName).append(' ').append(pi.versionName).append(" (").append(pi.getLongVersionCode()).append(")\n");
        } catch (Exception ignored) {}
        b.append(asset(c, "fc27-build.txt"));
        b.append("aparelho\t").append(Build.MANUFACTURER).append(' ').append(Build.MODEL).append(" (").append(Build.DEVICE).append(")\n");
        if (Build.VERSION.SDK_INT >= 31) b.append("soc\t").append(Build.SOC_MANUFACTURER).append(' ').append(Build.SOC_MODEL).append('\n');
        b.append("android\t").append(Build.VERSION.RELEASE).append(" (API ").append(Build.VERSION.SDK_INT).append(")\n");
        b.append("abis\t").append(Arrays.toString(Build.SUPPORTED_ABIS)).append('\n');
        ActivityManager am = (ActivityManager) c.getSystemService(Context.ACTIVITY_SERVICE);
        ActivityManager.MemoryInfo mi = new ActivityManager.MemoryInfo(); am.getMemoryInfo(mi);
        b.append(String.format(Locale.ROOT, "ram\ttotal %.2f GiB, disponível %.2f GiB\n", mi.totalMem / 1073741824.0, mi.availMem / 1073741824.0));
        try {
            StatFs fs = new StatFs(root(c).getPath());
            b.append(String.format(Locale.ROOT, "armazenamento\tlivre %.2f GiB de %.2f GiB\n", fs.getAvailableBytes() / 1073741824.0, fs.getTotalBytes() / 1073741824.0));
        } catch (Exception ignored) {}
        b.append("controles\n").append(Controls.describe(c));
        b.append("--- instalação (ident.tsv) ---\n").append(identTsv == null ? "nenhuma instalação pronta\n" : identTsv);
        b.append("--- último marco ---\n").append(lastMilestone(c)).append('\n');
        b.append("--- última execução do runtime ---\n").append(readText(new File(root(c), "ultima-execucao.txt"))).append('\n');
        b.append("--- último autoteste ---\n").append(readText(new File(root(c), "ultimo-autoteste.txt"))).append('\n');
        b.append("--- builds conhecidas ---\n").append(Core.builds());
        return b.toString();
    }

    static String asset(Context c, String name) {
        try (InputStream in = c.getAssets().open(name)) { return new String(readAll(in), StandardCharsets.UTF_8); } catch (IOException e) { return ""; }
    }

    static byte[] readAll(InputStream in) throws IOException {
        java.io.ByteArrayOutputStream o = new java.io.ByteArrayOutputStream();
        byte[] buf = new byte[65536];
        for (int n; (n = in.read(buf)) > 0; ) o.write(buf, 0, n);
        return o.toByteArray();
    }

    private static String tail(File f, int max) {
        try (RandomAccessFile r = new RandomAccessFile(f, "r")) {
            long n = r.length(), from = Math.max(0, n - max);
            byte[] b = new byte[(int) (n - from)];
            r.seek(from); r.readFully(b);
            return (from > 0 ? "[… início cortado …]\n" : "") + new String(b, StandardCharsets.UTF_8);
        } catch (IOException e) { return "[" + f.getName() + " ilegível]"; }
    }

    private static void put(ZipOutputStream z, String name, String text, String allow) throws IOException {
        z.putNextEntry(new ZipEntry(name));
        z.write(Core.redact(text, allow).getBytes(StandardCharsets.UTF_8));
        z.closeEntry();
    }

    /** Escreve o .zip em uri. allow: os build IDs da instalação (32 hex, separados por espaço), que ficam no texto. */
    static void export(Context c, Uri uri, String identTsv, String allow) throws IOException {
        try (OutputStream os = c.getContentResolver().openOutputStream(uri); ZipOutputStream z = new ZipOutputStream(os)) {
            put(z, "resumo.txt", summary(c, identTsv), allow);
            File own = logFile(c);
            if (own.isFile()) put(z, "fc27.log", tail(own, 2 << 20), allow);
            File rep = new File(new File(root(c), "current"), "recomp.txt");
            if (rep.isFile()) put(z, "recomp.txt", tail(rep, 1 << 20), allow);
            File[] logs = new File(root(c), "logs").listFiles((d, n) -> n.endsWith(".log"));
            if (logs != null) {
                Arrays.sort(logs, (a, b2) -> Long.compare(b2.lastModified(), a.lastModified()));
                for (int i = 0; i < Math.min(6, logs.length); i++) put(z, "runtime/" + logs[i].getName(), tail(logs[i], 3 << 20), allow);
            }
        }
    }
}
