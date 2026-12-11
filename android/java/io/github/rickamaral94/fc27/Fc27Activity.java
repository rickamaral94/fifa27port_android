package io.github.rickamaral94.fc27;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ComponentName;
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
 * A tela do FC 27 Amaral: escolher o NSP do jogo-base, o NSP do update e as chaves; Preparar jogo (identifica, confere espaço, importa para um .nup
 * numa área temporária e só então troca a instalação); Jogar (entrega o .nup ao runtime do Peanuts Native, que prepara código e shaders na primeira
 * vez e depois inicia o jogo); Exportar diagnóstico; Autoteste ARM64. Ao reabrir, a instalação pronta é reconhecida sem importar de novo.
 */
public class Fc27Activity extends Activity {
    private static final int PICK_BASE = 1, PICK_UPDATE = 2, PICK_KEYS = 3, PICK_TITLEKEYS = 4, SAVE_DIAG = 5;
    private static final String TID = "0100C49025D3E000";

    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final AtomicBoolean busy = new AtomicBoolean();
    private SharedPreferences prefs;

    private TextView status, ident, baseLabel, updateLabel, keysLabel, titleKeysLabel, progressText, milestone;
    private Button btnBase, btnUpdate, btnKeys, btnTitleKeys, btnPrepare, btnPlay, btnCancel, btnDiag, btnSelftest, btnRuntime, btnForgetKeys;
    private ProgressBar progress;
    private String lastSelftest;

    private File root() { return Diag.root(this); }
    // a mesma pasta que o runtime do Peanuts lê (PeanutsPrefs.keysFile): o jogador escolhe as chaves uma vez só; o manifesto
    // (data_extraction_rules) tira files/keys de backups e transferências de aparelho
    private File keysDir() { return new File(getFilesDir(), "keys"); }
    private File prodKeys() { return new File(keysDir(), "prod.keys"); }
    private File titleKeys() { return new File(keysDir(), "title.keys"); }
    private File nup() { return new File(new File(root(), "current"), "game.nup"); }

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
        col.addView(text("EA SPORTS FC 27 de Nintendo Switch (1ª geração), a partir da sua própria cópia. Runtime: Peanuts Native.", 14, false));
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
        ident = text("", 13, false); ident.setTypeface(Typeface.MONOSPACE); ident.setPadding(0, dp(8), 0, 0); col.addView(ident);

        col.addView(header("3. Ferramentas"));
        btnDiag = button("Exportar diagnóstico", v -> exportDiag()); col.addView(btnDiag);
        btnSelftest = button("Autoteste ARM64", v -> selftest()); col.addView(btnSelftest);
        btnRuntime = button("Configurações do runtime (driver de GPU, controles)", v -> openRuntime()); col.addView(btnRuntime);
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
        b.append("Plataforma: ").append(t.s("platform")).append("   Jogo: ").append(t.s("name").isEmpty() ? "?" : t.s("name")).append('\n');
        b.append("Base: ").append(t.s("base_tid")).append(" v").append(t.s("base_version")).append('\n');
        if (t.i("has_update") == 1) b.append("Update: ").append(t.s("update_tid")).append(" v").append(t.s("update_version")).append('\n');
        b.append("Versão: ").append(t.s("display")).append("   60 fps no perfil: ").append(t.i("fps_lock") == 1 ? "sim" : "não").append('\n');
        b.append("main: ").append(t.s("main_build")).append('\n');
        b.append("sdk:  ").append(t.s("sdk_build")).append('\n');
        b.append("NRO do renderizador: ").append(t.i("nro_found") == 1 ? "encontrado, build " + t.s("nro_build") : "não encontrado").append('\n');
        b.append("NRRs: ").append(t.s("nrr_count")).append('\n');
        if (!t.s("message").isEmpty()) b.append('\n').append(t.s("message")).append('\n');
        return b.toString();
    }

    private void setBusy(boolean on) {
        busy.set(on);
        for (Button x : new Button[]{btnBase, btnUpdate, btnKeys, btnTitleKeys, btnPrepare, btnPlay, btnDiag, btnSelftest, btnRuntime, btnForgetKeys}) x.setEnabled(!on);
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
            ParcelFileDescriptor p = a.getContentResolver().openFileDescriptor(Uri.parse(uri), "r");
            if (p == null) throw new IOException("o provedor não abriu o arquivo");
            fds.add(p);
            return "/proc/self/fd/" + p.getFd();   // leitura direta, em blocos, com offsets de 64 bits, pelo nximport
        }
        @Override public void close() { for (ParcelFileDescriptor p : fds) try { p.close(); } catch (IOException ignored) {} }
    }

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
            String before = Core.readyIdent(r);
            String oldMain = before == null ? "" : new Tsv(before).s("main_build");
            String err = Core.begin(r);
            if (!err.isEmpty()) { done("Não foi possível criar a área temporária: " + err, false); return; }
            try (Opened o = new Opened()) {
                String base = o.open(this, baseUri), upd = updUri == null ? "" : o.open(this, updUri);
                File identPath = new File(new File(r, "staging"), "ident.pending");
                String tsv = Core.identify(prodKeys().getPath(), base, upd, new File(r, "tmp").getPath(), identPath.getPath());
                Tsv t = new Tsv(tsv);
                int v = t.i("verdict");
                Diag.log(this, "[marco] identificação: " + Tsv.verdictText(v) + "; versão " + t.s("display") + "; main " + t.s("main_build") + "; sdk " + t.s("sdk_build")
                        + "; NRO " + (t.i("nro_found") == 1 ? t.s("nro_build") : "ausente"));
                ui.post(() -> ident.setText(describe(t)));
                if (v == Tsv.MISMATCH || v == Tsv.WRONG_GAME || v == Tsv.SWITCH2 || v == Tsv.ERROR) {
                    Core.abort(r);
                    done("Preparação recusada: " + Tsv.verdictText(v) + ". A instalação atual foi preservada.", false);
                    return;
                }
                if (v == Tsv.UNKNOWN_BUILD || v == Tsv.BASE_ONLY) {
                    if (!confirm(v == Tsv.UNKNOWN_BUILD
                            ? "A build do main (" + t.s("main_build") + ") não está no perfil do Peanuts. Ela foi registrada no log. Continuar com o perfil genérico (30 fps)?"
                            : "Só o jogo-base foi escolhido. O perfil publicado do Peanuts é das updates 1.8d.6523, 1.8d.f570 e 1.8f.2caf. Continuar com a base?")) {
                        Core.abort(r);
                        done("Preparação cancelada. A instalação atual foi preservada.", false);
                        return;
                    }
                }
                String sp = Core.spaceCheck(r, t.l("content_size"));
                if (sp.startsWith("falta")) {
                    Core.abort(r);
                    String[] f = sp.split("\t", 4);
                    Diag.log(this, "[preparar] espaço insuficiente: " + sp.replace('\t', ' '));
                    done(f.length > 3 ? f[3] : "Espaço insuficiente.", false);
                    return;
                }
                ui.post(() -> { progress.setIndeterminate(false); progress.setProgress(0); toastLine("Importando para a área temporária…"); });
                List<String> in = new ArrayList<>();
                in.add(base);
                if (!upd.isEmpty()) in.add(upd);
                final long t0 = System.nanoTime();
                final long[] lastUi = {0};
                String ierr = Core.importNup(new File(new File(r, "staging"), "game.nup").getPath(), in.toArray(new String[0]), TID, (step, d, total) -> {
                    long now = System.nanoTime();
                    if (now - lastUi[0] < 150_000_000L && d < total) return;   // o nximport avisa a cada MiB: a tela só precisa de ~7 por segundo
                    lastUi[0] = now;
                    double s = (now - t0) / 1e9, mbs = s > 0 ? d / 1048576.0 / s : 0;
                    ui.post(() -> {
                        progress.setProgress(total > 0 ? (int) (d * 1000 / total) : 0);
                        progressText.setText(String.format(Locale.ROOT, "%s — %.2f de %.2f GiB (%.0f MB/s)", step, d / 1073741824.0, total / 1073741824.0, mbs));
                    });
                });
                if (!ierr.isEmpty()) {
                    Core.abort(r);
                    boolean cancelled = ierr.contains("stopped");
                    Diag.log(this, "[preparar] " + (cancelled ? "cancelado pelo jogador" : "importação falhou: " + ierr));
                    done((cancelled ? "Importação cancelada." : "A importação falhou: " + ierr) + " A instalação atual foi preservada.", false);
                    return;
                }
                String cm = Core.commit(r, identPath.getPath());
                if (!cm.startsWith("ok")) { Core.abort(r); done("Não foi possível concluir a instalação: " + cm, false); return; }
                int inv = Integer.parseInt(cm.split("\t")[1]);
                if (!oldMain.isEmpty() && !oldMain.equals(t.s("main_build"))) inv += dropRuntimePack();
                Diag.log(this, String.format(Locale.ROOT, "[marco] instalação pronta: %s em %.0f s%s", t.s("display"), (System.nanoTime() - t0) / 1e9,
                        inv > 0 ? "; " + inv + " cache(s) da build anterior invalidado(s), saves preservados" : ""));
                done("Instalação pronta" + (inv > 0 ? " (caches da build anterior apagados; saves preservados)" : "")
                        + ". Toque em Jogar: na primeira vez o runtime reescreve o código e prepara os shaders.", true);
            } catch (IOException e) {
                Core.abort(r);
                done("Não foi possível abrir um dos arquivos: " + e.getMessage() + ". Se ele está na nuvem, copie-o para o aparelho.", false);
            }
        });
    }

    /**
     * O runtime guarda o código reescrito e os shaders traduzidos em packs/<TID> (AppStorage.pack), ou na pasta de build que o jogador escolheu nas
     * configurações do runtime. Eles valem para um main só: quando o update troca o main, o pack é afastado por renomeação e apagado, e o runtime
     * monta outro no próximo Jogar. Os saves ficam em saves/<TID> e não são tocados.
     */
    private int dropRuntimePack() {
        int n = 0;
        File ext = getExternalFilesDir(null);
        java.util.List<File> places = new java.util.ArrayList<>();
        places.add(new File(new File(ext != null ? ext : getFilesDir(), "packs"), TID));
        try { File b = dev.peanuts.PeanutsPrefs.buildPackDir(this, TID); if (b != null) places.add(b); } catch (RuntimeException ignored) { }
        for (File p : places) {
            if (!p.exists()) continue;
            File gone = new File(p.getParentFile(), p.getName() + ".invalidado-" + System.currentTimeMillis());
            if (p.renameTo(gone)) { deleteTree(gone); n++; Diag.log(this, "[instalação] pack do runtime da build anterior apagado: " + p.getName()); }
            else Diag.log(this, "[instalação] AVISO: o pack do runtime da build anterior não pôde ser afastado; use Configurações do runtime › Storage › Build again");
        }
        return n;
    }

    private static void deleteTree(File f) {
        // um link simbólico é apagado como link: nada fora do pack é seguido
        File[] kids = f.isDirectory() && !java.nio.file.Files.isSymbolicLink(f.toPath()) ? f.listFiles() : null;
        if (kids != null) for (File k : kids) deleteTree(k);
        //noinspection ResultOfMethodCallIgnored
        f.delete();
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
        File g = nup();
        if (!g.isFile()) { toastLine("Nenhuma instalação pronta."); return; }
        Diag.log(this, "[marco] jogar: entregue ao runtime (" + g.getName() + ")");
        Intent i = new Intent().setComponent(new ComponentName(getPackageName(), "dev.nxnative.android.FrontendLaunch"))
                .putExtra("game", g.getPath());
        try { startActivity(i); }
        catch (Exception e) { toastLine("O runtime não abriu: " + e.getMessage()); Diag.log(this, "[jogar] runtime não abriu: " + e); }
    }

    private void openRuntime() {
        try { startActivity(new Intent().setComponent(new ComponentName(getPackageName(), "dev.nxnative.android.MainActivity"))); }
        catch (Exception e) { toastLine("As configurações do runtime não abriram: " + e.getMessage()); }
    }

    // ---------------------------------------------------------------------------------------------------------------- ferramentas
    private void selftest() {
        setBusy(true);
        progress.setIndeterminate(true);
        worker.execute(() -> {
            String out;
            try (InputStream in = getAssets().open("fc27selftest.nso")) {
                byte[] nso = Diag.readAll(in);
                String a = Core.selftest(nso, 0), b = Core.selftest(nso, 1);
                boolean ok = a.startsWith("rc\t0") && a.contains("FC27-SELFTEST ok") && b.startsWith("rc\t1") && b.contains("svc 0x7f");
                out = (ok ? "AUTOTESTE ARM64 APROVADO\n" : "AUTOTESTE ARM64 REPROVADO\n") + a + "\n" + b;
                Diag.log(this, "[autoteste] " + (ok ? "aprovado" : "reprovado"));
            } catch (IOException e) { out = "O executável de teste não está no APK: " + e.getMessage(); }
            lastSelftest = out;
            final String shown = out;
            ui.post(() -> { setBusy(false); ident.setText(shown); toastLine(shown.split("\n")[0]); });
        });
    }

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
            String allow = TextUtils.join(" ", new String[]{t.s("main_build"), t.s("sdk_build"), t.s("nro_build")});
            String msg;
            try { Diag.export(this, u, tsv, lastSelftest, allow); msg = "Diagnóstico exportado (sem chaves, sem caminhos do seu armazenamento)."; Diag.log(this, "[diagnóstico] exportado"); }
            catch (IOException e) { msg = "O diagnóstico não foi gravado: " + e.getMessage(); }
            final String m = msg;
            ui.post(() -> { setBusy(false); toastLine(m); });
        });
    }
}
