package io.github.rickamaral94.fc27;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.SharedPreferences;
import android.database.Cursor;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.View;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * A tela do FC 27 Amaral: escolher o NSP do jogo-base, o NSP do update e as chaves; Preparar jogo (identifica a cópia, confere o espaço, extrai o
 * ExeFS e o NRO do renderizador e recompila os módulos para .fx numa área temporária, e só então troca a instalação); Jogar (abre o runtime próprio no
 * processo :game); Controles; Exportar diagnóstico; Autoteste do runtime. Ao reabrir, a instalação pronta é reconhecida sem preparar de novo.
 */
public class Fc27Activity extends Activity {
    private static final int PICK_BASE = 1, PICK_UPDATE = 2, PICK_KEYS = 3, PICK_TITLEKEYS = 4, SAVE_DIAG = 5;
    private static final String TID = "0100C49025D3E000";

    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final AtomicBoolean busy = new AtomicBoolean();
    private SharedPreferences prefs;

    private TextView status, ident, baseLabel, updateLabel, keysLabel, titleKeysLabel, progressText, milestone;
    private Button btnBase, btnUpdate, btnKeys, btnTitleKeys, btnPrepare, btnPlay, btnCancel, btnDiag, btnSelftest, btnPad, btnForgetKeys;
    private TextView pads, lastRun;
    private ProgressBar progress;
    private File root() { return Diag.root(this); }
    // armazenamento privado do app; o manifesto (data_extraction_rules) tira files/keys de backups e transferências de aparelho
    private File keysDir() { return new File(getFilesDir(), "keys"); }
    private File prodKeys() { return new File(keysDir(), "prod.keys"); }
    private File titleKeys() { return new File(keysDir(), "title.keys"); }

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        prefs = getSharedPreferences("fc27", MODE_PRIVATE);
        setContentView(buildUi());
        //noinspection ResultOfMethodCallIgnored
        root().mkdirs();
        Diag.log(this, "[app] aberto");
        worker.execute(() -> {
            String what = Core.recover(root().getPath());
            if (!what.isEmpty()) Diag.log(this, "[recuperação] " + what);
            ui.post(() -> { if (!what.isEmpty()) toastLine("Recuperação: " + what); refresh(); });
        });
    }

    @Override protected void onResume() { super.onResume(); if (!busy.get()) refresh(); }

    @Override protected void onDestroy() { super.onDestroy(); worker.shutdown(); }

    // ---------------------------------------------------------------------------------------------------------------- tela
    private View buildUi() {
        ScrollView sv = new ScrollView(this);
        sv.setBackgroundColor(0xFF0E1A12);
        LinearLayout col = new LinearLayout(this);
        col.setOrientation(LinearLayout.VERTICAL);
        int pad = dp(20);
        col.setPadding(pad, pad, pad, pad);
        sv.addView(col);

        TextView title = text("FC 27 Amaral", 26, true);
        col.addView(title);
        col.addView(text("EA SPORTS FC 27 de Nintendo Switch (1ª geração), a partir da sua própria cópia. Port por recompilação: o código do jogo roda "
                + "nativo no ARM64 sobre um runtime próprio.", 14, false));
        status = text("", 16, true); status.setPadding(0, dp(12), 0, dp(4)); col.addView(status);
        milestone = text("", 12, false); milestone.setTextColor(0xFF9FB8A6); col.addView(milestone);

        col.addView(header("1. Arquivos"));
        btnBase = button("Escolher o NSP do jogo-base", v -> pick(PICK_BASE)); col.addView(btnBase);
        baseLabel = text("", 13, false); col.addView(baseLabel);
        btnUpdate = button("Escolher o NSP do update", v -> pick(PICK_UPDATE)); col.addView(btnUpdate);
        updateLabel = text("", 13, false); col.addView(updateLabel);
        btnKeys = button("Escolher prod.keys", v -> pick(PICK_KEYS)); col.addView(btnKeys);
        keysLabel = text("", 13, false); col.addView(keysLabel);
        btnTitleKeys = button("Escolher title.keys (opcional)", v -> pick(PICK_TITLEKEYS)); col.addView(btnTitleKeys);
        titleKeysLabel = text("", 13, false); col.addView(titleKeysLabel);
        btnForgetKeys = button("Apagar as chaves guardadas", v -> forgetKeys()); col.addView(btnForgetKeys);

        col.addView(header("2. Preparar e jogar"));
        btnPrepare = button("Preparar jogo", v -> prepare()); col.addView(btnPrepare);
        progress = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        progress.setMax(1000); progress.setVisibility(View.GONE); col.addView(progress);
        progressText = text("", 13, false); col.addView(progressText);
        btnCancel = button("Cancelar", v -> { Core.cancel(true); progressText.setText("Cancelando…"); });
        btnCancel.setVisibility(View.GONE); col.addView(btnCancel);
        btnPlay = button("Jogar", v -> play()); col.addView(btnPlay);
        lastRun = text("", 13, false); lastRun.setTypeface(Typeface.MONOSPACE); lastRun.setTextColor(0xFFFFD59A); col.addView(lastRun);
        ident = text("", 13, false); ident.setTypeface(Typeface.MONOSPACE); ident.setPadding(0, dp(8), 0, 0); col.addView(ident);

        col.addView(header("3. Controles"));
        pads = text("", 13, false); col.addView(pads);
        btnPad = button("Escolher o controle preferido", v -> choosePad()); col.addView(btnPad);

        col.addView(header("4. Ferramentas"));
        btnDiag = button("Exportar diagnóstico", v -> exportDiag()); col.addView(btnDiag);
        btnSelftest = button("Autoteste do runtime", v -> selftest()); col.addView(btnSelftest);
        return sv;
    }

    private TextView text(String s, int sp, boolean bold) {
        TextView t = new TextView(this);
        t.setText(s); t.setTextSize(sp); t.setTextColor(0xFFE8F2EA);
        if (bold) t.setTypeface(Typeface.DEFAULT_BOLD);
        return t;
    }

    private TextView header(String s) {
        TextView t = text(s, 18, true);
        t.setTextColor(0xFF7FE0A0); t.setPadding(0, dp(18), 0, dp(6));
        return t;
    }

    private Button button(String s, View.OnClickListener l) {
        Button b = new Button(this);
        b.setText(s); b.setAllCaps(false); b.setTextSize(16); b.setTextColor(Color.WHITE);
        b.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
        GradientDrawable bg = new GradientDrawable(); bg.setCornerRadius(dp(8)); bg.setColor(0xFF1F3A28); bg.setStroke(dp(2), 0x00000000);
        b.setBackground(bg);
        b.setOnFocusChangeListener((v, f) -> bg.setStroke(dp(2), f ? 0xFF7FE0A0 : 0x00000000));   // o foco do controle fica visível
        b.setFocusable(true);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.topMargin = dp(6);
        b.setLayoutParams(lp);
        b.setOnClickListener(l);
        return b;
    }

    private int dp(int v) { return Math.round(v * getResources().getDisplayMetrics().density); }

    private void toastLine(String s) { progressText.setText(s); }

    private void refresh() {
        baseLabel.setText(label("base", "nenhum arquivo escolhido"));
        updateLabel.setText(label("update", "nenhum (opcional, mas o perfil publicado é das updates)"));
        keysLabel.setText(prodKeys().isFile() ? "prod.keys guardado neste aparelho (só o app lê)" : "nenhum prod.keys guardado");
        titleKeysLabel.setText(titleKeys().isFile() ? "title.keys guardado" : "sem title.keys (só é preciso se o ticket do NSP faltar)");
        btnForgetKeys.setEnabled(prodKeys().isFile() || titleKeys().isFile());
        String m = Diag.lastMilestone(this);
        milestone.setText(m.isEmpty() ? "" : "Último marco: " + m);
        pads.setText(Controls.describe(this));
        String run = Diag.readText(new File(root(), "ultima-execucao.txt"));
        lastRun.setText(run.isEmpty() ? "" : "Última execução:\n" + run);
        worker.execute(() -> {
            String tsv = Core.readyIdent(root().getPath());
            ui.post(() -> {
                if (tsv != null) {
                    Tsv t = new Tsv(tsv);
                    status.setText("Pronto para jogar: FC 27 " + t.s("display") + (t.i("has_update") == 1 ? "" : " (só a base)"));
                    btnPlay.setEnabled(true);
                    ident.setText(describe(t));
                    if (!busy.get()) btnPlay.requestFocus();
                } else {
                    status.setText("Nenhuma instalação pronta. Escolha os arquivos e toque em Preparar jogo.");
                    btnPlay.setEnabled(false);
                    if (!busy.get()) btnBase.requestFocus();
                }
            });
        });
    }

    private String label(String key, String none) {
        String n = prefs.getString(key + "_name", null);
        if (n == null) return none;
        long size = prefs.getLong(key + "_size", -1);
        return n + (size > 0 ? String.format(Locale.ROOT, " (%.2f GiB)", size / 1073741824.0) : "");
    }

    private static String describe(Tsv t) {
        StringBuilder b = new StringBuilder();
        b.append("Resultado: ").append(Tsv.verdictText(t.i("verdict"))).append('\n');
        b.append("Plataforma: ").append(t.s("platform")).append("   Programa: ").append(t.s("npdm_name").isEmpty() ? "?" : t.s("npdm_name")).append('\n');
        b.append("Base: ").append(t.s("base_tid")).append(" v").append(t.s("base_version")).append('\n');
        if (t.i("has_update") == 1) b.append("Update: ").append(t.s("update_tid")).append(" v").append(t.s("update_version")).append('\n');
        b.append("Versão: ").append(t.s("display")).append('\n');
        b.append("main: ").append(t.s("main_build")).append('\n');
        b.append("sdk:  ").append(t.s("sdk_build")).append('\n');
        b.append("Módulos: ").append(t.s("modules")).append('\n');
        b.append("NRO do renderizador: ").append(t.i("nro_found") == 1 ? "encontrado, build " + t.s("nro_build") : "não encontrado").append('\n');
        b.append("NRRs: ").append(t.s("nrr_count")).append("   RomFS: ").append(t.s("romfs_files")).append(" arquivos\n");
        if (!t.s("message").isEmpty()) b.append('\n').append(t.s("message").replace("\\n", "\n")).append('\n');
        return b.toString();
    }

    private void setBusy(boolean on) {
        busy.set(on);
        for (Button x : new Button[]{btnBase, btnUpdate, btnKeys, btnTitleKeys, btnPrepare, btnPlay, btnDiag, btnSelftest, btnPad, btnForgetKeys}) x.setEnabled(!on);
        btnCancel.setVisibility(on ? View.VISIBLE : View.GONE);
        progress.setVisibility(on ? View.VISIBLE : View.GONE);
        if (on) { getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON); btnCancel.requestFocus(); }
        else getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    }

    // ---------------------------------------------------------------------------------------------------------------- seleção
    private void pick(int what) {
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*");
        startActivityForResult(i, what);
    }

    @Override protected void onActivityResult(int req, int res, Intent data) {
        super.onActivityResult(req, res, data);
        if (res != RESULT_OK || data == null || data.getData() == null) {
            if (req == PICK_UPDATE) { prefs.edit().remove("update_uri").remove("update_name").remove("update_size").apply(); refresh(); }   // cancelar o opcional limpa
            return;
        }
        Uri u = data.getData();
        if (req == SAVE_DIAG) { writeDiag(u); return; }
        try { getContentResolver().takePersistableUriPermission(u, Intent.FLAG_GRANT_READ_URI_PERMISSION); } catch (SecurityException ignored) {}
        String name = "arquivo"; long size = -1;
        try (Cursor c = getContentResolver().query(u, null, null, null, null)) {
            if (c != null && c.moveToFirst()) {
                int n = c.getColumnIndex(OpenableColumns.DISPLAY_NAME), s = c.getColumnIndex(OpenableColumns.SIZE);
                if (n >= 0) name = c.getString(n);
                if (s >= 0 && !c.isNull(s)) size = c.getLong(s);
            }
        }
        if (req == PICK_BASE || req == PICK_UPDATE) {
            String key = req == PICK_BASE ? "base" : "update";
            prefs.edit().putString(key + "_uri", u.toString()).putString(key + "_name", name).putLong(key + "_size", size).apply();
            Diag.log(this, "[arquivos] " + key + " escolhido: " + extension(name) + ", " + size + " bytes");
        } else {
            File dst = req == PICK_KEYS ? prodKeys() : titleKeys();
            final String shown = name;
            worker.execute(() -> {
                String err = copyKeys(u, dst);
                ui.post(() -> { toastLine(err == null ? (req == PICK_KEYS ? "prod.keys" : "title.keys") + " guardado." : err); refresh(); });
            });
            Diag.log(this, "[arquivos] " + (req == PICK_KEYS ? "prod.keys" : "title.keys") + " escolhido (" + extension(shown) + ")");
        }
        refresh();
    }

    private static String extension(String n) { int d = n.lastIndexOf('.'); return d >= 0 ? "*" + n.substring(d) : "(sem extensão)"; }

    /** Copia bytes do provedor para o armazenamento privado do app, fora do backup (sem passar por String). */
    private String copyKeys(Uri u, File dst) {
        //noinspection ResultOfMethodCallIgnored
        dst.getParentFile().mkdirs();
        File tmp = new File(dst.getPath() + ".tmp");
        try (InputStream in = getContentResolver().openInputStream(u); OutputStream out = new FileOutputStream(tmp)) {
            if (in == null) return "O arquivo de chaves não abriu.";
            byte[] buf = new byte[8192]; long total = 0;
            for (int n; (n = in.read(buf)) > 0; ) { out.write(buf, 0, n); total += n; if (total > 1 << 20) return "Arquivo de chaves grande demais (mais de 1 MiB): é mesmo um prod.keys?"; }
        } catch (IOException e) {
            //noinspection ResultOfMethodCallIgnored
            tmp.delete();
            return "Não foi possível ler as chaves: " + e.getMessage();
        }
        return tmp.renameTo(dst) ? null : "Não foi possível guardar as chaves.";
    }

    private void forgetKeys() {
        //noinspection ResultOfMethodCallIgnored
        prodKeys().delete();
        //noinspection ResultOfMethodCallIgnored
        titleKeys().delete();
        Diag.log(this, "[arquivos] chaves apagadas");
        refresh();
    }

    // ---------------------------------------------------------------------------------------------------------------- preparar
    private static final class Opened implements AutoCloseable {
        final List<ParcelFileDescriptor> fds = new ArrayList<>();
        String open(Activity a, String uri) throws IOException {
            if (uri == null) return null;
            ParcelFileDescriptor p = a.getContentResolver().openFileDescriptor(Uri.parse(uri), "r");
            if (p == null) throw new IOException("o provedor não abriu o arquivo");
            fds.add(p);
            return "/proc/self/fd/" + p.getFd();   // leitura direta, em blocos, com offsets de 64 bits, pelo nximport
        }
        @Override public void close() { for (ParcelFileDescriptor p : fds) try { p.close(); } catch (IOException ignored) {} }
    }

    private static final String[] STAGES = {"Identificando", "Extraindo o ExeFS e o NRO", "Recompilando os módulos"};

    private void prepare() {
        String baseUri = prefs.getString("base_uri", null), updUri = prefs.getString("update_uri", null);
        if (baseUri == null) { toastLine("Escolha primeiro o NSP do jogo-base."); btnBase.requestFocus(); return; }
        if (!prodKeys().isFile()) { toastLine("Escolha primeiro o seu prod.keys."); btnKeys.requestFocus(); return; }
        setBusy(true);
        progress.setIndeterminate(true);
        toastLine("Identificando a sua cópia…");
        Diag.log(this, "[marco] preparar: início");
        worker.execute(() -> {
            String r = root().getPath();
            String keys = prodKeys().getPath(), tkeys = titleKeys().isFile() ? titleKeys().getPath() : null;
            try (Opened o = new Opened()) {
                String base = o.open(this, baseUri), upd = o.open(this, updUri);
                String tsv = Core.identify(keys, tkeys, base, upd);
                if (tsv.startsWith("erro\t")) {
                    Diag.log(this, "[identificar] falhou: " + tsv.substring(5));
                    done("Não foi possível identificar: " + tsv.substring(5) + " A instalação atual foi preservada.", false);
                    return;
                }
                Tsv t = new Tsv(tsv);
                int v = t.i("verdict");
                Diag.log(this, "[marco] identificação: " + Tsv.verdictText(v) + "; versão " + t.s("display") + "; main " + t.s("main_build") + "; sdk " + t.s("sdk_build")
                        + "; módulos " + t.s("modules") + "; NRO " + (t.i("nro_found") == 1 ? t.s("nro_build") : "ausente"));
                ui.post(() -> ident.setText(describe(t)));
                if (v >= Tsv.MISMATCH) { Diag.log(this, "[identificar] recusada: " + Tsv.verdictText(v)); done("Preparação recusada: " + Tsv.verdictText(v) + ". A instalação atual foi preservada.", false); return; }
                if (v == Tsv.UNKNOWN_BUILD || v == Tsv.BASE_ONLY) {
                    if (!confirm(v == Tsv.UNKNOWN_BUILD
                            ? "A build do main (" + t.s("main_build") + ") não está na lista de builds conhecidas. Ela foi identificada e registrada no log. Continuar?"
                            : "Só o jogo-base foi escolhido (sem update). Continuar com a base?")) {
                        done("Preparação cancelada. A instalação atual foi preservada.", false);
                        return;
                    }
                }
                ui.post(() -> { progress.setIndeterminate(false); progress.setProgress(0); });
                final long t0 = System.nanoTime();
                final long[] lastUi = {0};
                String res = Core.prepare(keys, tkeys, base, upd, r, (stage, d, total) -> {
                    long now = System.nanoTime();
                    if (now - lastUi[0] < 150_000_000L && d < total) return;
                    lastUi[0] = now;
                    double s = (now - t0) / 1e9;
                    ui.post(() -> {
                        progress.setProgress(total > 0 ? (int) (d * 1000 / total) : 0);
                        progressText.setText(stage == 1
                                ? String.format(Locale.ROOT, "%s — %.1f de %.1f MiB (%.0f s)", STAGES[1], d / 1048576.0, total / 1048576.0, s)
                                : String.format(Locale.ROOT, "%s — %d de %d", STAGES[Math.min(stage, 2)], d, total));
                    });
                });
                if (!res.startsWith("ok\t")) {
                    String why = res.startsWith("erro\t") ? res.substring(5) : res;
                    Diag.log(this, "[preparar] não concluída: " + why);
                    done(why, false);
                    return;
                }
                int nl = res.indexOf('\n');
                int inv = Integer.parseInt(res.substring(3, nl < 0 ? res.length() : nl).trim());
                Tsv done = new Tsv(nl < 0 ? "" : res.substring(nl + 1));
                Diag.log(this, String.format(Locale.ROOT, "[marco] instalação pronta: %s, módulos %s, em %.0f s%s", done.s("display"), done.s("modules"),
                        (System.nanoTime() - t0) / 1e9, inv > 0 ? "; " + inv + " cache(s) da build anterior invalidado(s), saves preservados" : ""));
                done("Instalação pronta" + (inv > 0 ? " (caches da build anterior apagados; saves preservados)" : "") + ". Toque em Jogar.", true);
            } catch (IOException e) {
                Diag.log(this, "[arquivos] não abriu: " + e.getMessage());
                done("Não foi possível abrir um dos arquivos: " + e.getMessage() + ". Se ele está na nuvem, copie-o para o aparelho.", false);
            } catch (RuntimeException e) {
                Diag.log(this, "[preparar] erro inesperado: " + e);
                done("Erro inesperado na preparação: " + e + ". A instalação atual foi preservada.", false);
            }
        });
    }

    /** Pergunta na UI e espera a resposta na thread de trabalho. */
    private boolean confirm(String question) {
        final Object lock = new Object();
        final boolean[] answer = {false, false};
        ui.post(() -> new AlertDialog.Builder(this).setTitle("Confirmar").setMessage(question)
                .setPositiveButton("Continuar", (d, w) -> { synchronized (lock) { answer[0] = true; answer[1] = true; lock.notifyAll(); } })
                .setNegativeButton("Cancelar", (d, w) -> { synchronized (lock) { answer[1] = true; lock.notifyAll(); } })
                .setOnCancelListener(d -> { synchronized (lock) { answer[1] = true; lock.notifyAll(); } })
                .show());
        synchronized (lock) { while (!answer[1]) try { lock.wait(); } catch (InterruptedException e) { return false; } }
        return answer[0];
    }

    private void done(String message, boolean ok) {
        ui.post(() -> {
            setBusy(false);
            toastLine(message);
            refresh();
            if (ok) btnPlay.requestFocus();
        });
    }

    // ---------------------------------------------------------------------------------------------------------------- jogar
    private void play() {
        Diag.log(this, "[marco] jogar: abrindo o runtime");
        startActivity(new Intent(this, GameActivity.class).putExtra(GameActivity.EXTRA_MODE, "game"));
    }

    private void selftest() {
        startActivity(new Intent(this, GameActivity.class).putExtra(GameActivity.EXTRA_MODE, "selftest"));
    }

    private void choosePad() {
        List<Controls.Pad> l = Controls.list();
        if (l.isEmpty()) { toastLine("Nenhum controle detectado."); return; }
        String[] names = new String[l.size()];
        for (int i = 0; i < names.length; i++) names[i] = l.get(i).toString();
        new AlertDialog.Builder(this).setTitle("Controle preferido").setItems(names, (d, w) -> {
            Controls.setPreferred(this, l.get(w));
            Diag.log(this, "[controles] preferido: " + l.get(w));
            refresh();
        }).show();
    }

    // ---------------------------------------------------------------------------------------------------------------- ferramentas
    private void exportDiag() {
        String name = "fc27-diagnostico-" + new java.text.SimpleDateFormat("yyyyMMdd-HHmmss", Locale.ROOT).format(new java.util.Date()) + ".zip";
        Intent i = new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("application/zip").putExtra(Intent.EXTRA_TITLE, name);
        startActivityForResult(i, SAVE_DIAG);
    }

    private void writeDiag(Uri u) {
        setBusy(true);
        progress.setIndeterminate(true);
        worker.execute(() -> {
            String tsv = Core.readyIdent(root().getPath());
            Tsv t = new Tsv(tsv);
            String allow = TextUtils.join(" ", new String[]{t.s("main_build"), t.s("sdk_build"), t.s("nro_build"), t.s("module_builds")});
            String msg;
            try { Diag.export(this, u, tsv, allow); msg = "Diagnóstico exportado (sem chaves, sem caminhos do seu armazenamento)."; Diag.log(this, "[diagnóstico] exportado"); }
            catch (IOException e) { msg = "O diagnóstico não foi gravado: " + e.getMessage(); }
            final String m = msg;
            ui.post(() -> { setBusy(false); toastLine(m); });
        });
    }
}
