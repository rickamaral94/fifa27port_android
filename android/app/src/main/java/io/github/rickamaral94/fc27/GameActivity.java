package io.github.rickamaral94.fc27;

import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import android.os.Process;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Date;
import java.util.List;
import java.util.Locale;

/**
 * O processo do jogo (:game). Inicia o runtime próprio (native/rt) sobre a instalação preparada: os módulos recompilados (.fx) rodam nativos e o
 * kernel do Horizon em alto nível atende os svcs. Hoje o boot vai até o primeiro svc, serviço ou comando que ainda não existe no runtime, e esta tela
 * mostra exatamente onde parou (marco, primeiro ausente, módulo+offset). O processo é descartado ao voltar: o runtime inicia uma vez por processo.
 * Modo "selftest": o mesmo caminho com o programa de teste ARM64 (assets/guest0.nso) no lugar do jogo.
 */
public class GameActivity extends Activity {
    static final String EXTRA_MODE = "mode";
    private final Handler ui = new Handler(Looper.getMainLooper());
    private TextView out;
    private final List<ParcelFileDescriptor> fds = new ArrayList<>();

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON | WindowManager.LayoutParams.FLAG_FULLSCREEN);
        LinearLayout col = new LinearLayout(this);
        col.setOrientation(LinearLayout.VERTICAL);
        col.setBackgroundColor(0xFF000000);
        int pad = Math.round(16 * getResources().getDisplayMetrics().density);
        col.setPadding(pad, pad, pad, pad);
        Button back = new Button(this);
        back.setText("Voltar"); back.setAllCaps(false);
        back.setOnClickListener(v -> leave());
        col.addView(back, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        ScrollView sv = new ScrollView(this);
        out = new TextView(this);
        out.setTextColor(0xFFDDEEDD); out.setTextSize(14); out.setTypeface(Typeface.MONOSPACE); out.setGravity(Gravity.START);
        sv.addView(out);
        col.addView(sv, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f));
        setContentView(col);
        back.requestFocus();
        boolean selftest = "selftest".equals(getIntent().getStringExtra(EXTRA_MODE));
        out.setText((selftest ? "Autoteste do runtime" : "FC 27 Amaral — runtime próprio") + "\n" + Game.hostCheck() + "\n\nIniciando…\n");
        new Thread(() -> run(selftest), "fc27-boot").start();
    }

    private void append(String s) { ui.post(() -> out.append(s)); }

    private String openFd(String uri) throws IOException {
        if (uri == null) return null;
        ParcelFileDescriptor p = getContentResolver().openFileDescriptor(Uri.parse(uri), "r");
        if (p == null) throw new IOException("o provedor não abriu o arquivo");
        fds.add(p);
        return "/proc/self/fd/" + p.getFd();
    }

    private void run(boolean selftest) {
        File root = Diag.root(this);
        File logs = new File(root, "logs");
        //noinspection ResultOfMethodCallIgnored
        logs.mkdirs();
        pruneLogs(logs);
        String stamp = new SimpleDateFormat("yyyyMMdd-HHmmss", Locale.ROOT).format(new Date());
        File log = new File(logs, (selftest ? "autoteste-" : "runtime-") + stamp + ".log");
        File saves = new File(new File(root, "saves"), "0100C49025D3E000");
        //noinspection ResultOfMethodCallIgnored
        saves.mkdirs();
        String result;
        try {
            if (selftest) {
                File dir = new File(getCacheDir(), "autoteste");
                byte[] nso;
                try (InputStream in = getAssets().open("guest0.nso")) { nso = Diag.readAll(in); }
                String err = Game.selftestInstall(nso, dir.getPath());
                if (!err.isEmpty()) throw new IOException(err);
                Diag.log(this, "[autoteste] runtime: início");
                result = Game.boot(dir.getPath(), log.getPath(), saves.getPath(), null, null, null, null, true);
                Tsv t = new Tsv(result.replace(": ", "\t"));
                boolean ok = t.i("status") == Game.EXITED && read(log).contains("FC27-GUEST ok");
                result = (ok ? "AUTOTESTE APROVADO" : "AUTOTESTE REPROVADO") + "\n" + result;
                Diag.log(this, "[autoteste] " + (ok ? "aprovado" : "reprovado: " + t.s("resultado")));
            } else {
                SharedPreferences prefs = getSharedPreferences("fc27", MODE_PRIVATE);
                File keys = new File(new File(getFilesDir(), "keys"), "prod.keys"), tkeys = new File(new File(getFilesDir(), "keys"), "title.keys");
                String base = openFd(prefs.getString("base_uri", null)), upd = openFd(prefs.getString("update_uri", null));
                Diag.log(this, "[marco] jogar: runtime próprio iniciado (controle: " + describePad() + ")");
                result = Game.boot(new File(root, "current").getPath(), log.getPath(), saves.getPath(), keys.isFile() ? keys.getPath() : null,
                        tkeys.isFile() ? tkeys.getPath() : null, base, upd, true);
                Tsv t = new Tsv(result.replace(": ", "\t"));
                Diag.log(this, "[marco] runtime: " + t.s("resultado") + "; marco: " + t.s("marco") + "; primeiro ausente: " + t.s("primeiro ausente")
                        + "; onde: " + t.s("onde"));
            }
        } catch (IOException e) {
            result = "Não foi possível iniciar: " + e.getMessage();
            Diag.log(this, "[jogar] " + result);
        }
        try (FileOutputStream f = new FileOutputStream(new File(root, selftest ? "ultimo-autoteste.txt" : "ultima-execucao.txt"))) {
            f.write(result.getBytes(StandardCharsets.UTF_8));
        } catch (IOException ignored) { }
        append("\n" + result + "\n\nLog completo: Exportar diagnóstico na tela inicial.\n");
    }

    private String describePad() { Controls.Pad p = Controls.current(this); return p == null ? "nenhum" : p.toString(); }

    private static String read(File f) {
        try (InputStream in = new java.io.FileInputStream(f)) { return new String(Diag.readAll(in), StandardCharsets.UTF_8); } catch (IOException e) { return ""; }
    }

    private static void pruneLogs(File dir) {
        File[] l = dir.listFiles((d, n) -> n.endsWith(".log"));
        if (l == null || l.length <= 12) return;
        Arrays.sort(l, (a, b) -> Long.compare(a.lastModified(), b.lastModified()));
        //noinspection ResultOfMethodCallIgnored
        for (int i = 0; i < l.length - 12; i++) l[i].delete();
    }

    private void leave() {
        for (ParcelFileDescriptor p : fds) try { p.close(); } catch (IOException ignored) { }
        startActivity(new Intent(this, Fc27Activity.class).addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP | Intent.FLAG_ACTIVITY_SINGLE_TOP));
        finish();
        // threads do jogo podem ter ficado paradas no runtime: o processo :game é descartado inteiro
        ui.postDelayed(() -> Process.killProcess(Process.myPid()), 300);
    }

    @Override public boolean onKeyDown(int code, KeyEvent e) {
        if (code == KeyEvent.KEYCODE_BACK || code == KeyEvent.KEYCODE_BUTTON_B) { leave(); return true; }
        return super.onKeyDown(code, e);
    }

    @Override public void onBackPressed() { leave(); }
}
