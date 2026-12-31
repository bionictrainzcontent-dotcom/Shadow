package oprek;
import android.app.*; import android.os.*; import android.view.*; import android.widget.*;
import android.content.*; import android.graphics.Color; import android.system.Os;

public class Overlay implements Application.ActivityLifecycleCallbacks {
  static boolean started;
  int zoom = 100, shadow = 150, dark = 42;
  int[] look = {100, 100, 100, 20};
  static final String[] KEY = {"TZ_TERANG", "TZ_KONTRAS", "TZ_WARNA", "TZ_HANGAT"};
  static final String[] NAME = {"Terang", "Kontras", "Warna", "Hangat (20 = netral)"};
  static final int[] MAX = {150, 150, 180, 40}, MIN = {50, 60, 0, 0};
  public static void start(Application app) {
    if (started) return; started = true;
    app.registerActivityLifecycleCallbacks(new Overlay());
  }
  void push(Context c) {
    try { Os.setenv("TZ_ZOOM", "" + zoom, true); Os.setenv("TZ_BAYANGAN", "" + shadow, true);
          Os.setenv("TZ_GELAP", "" + dark, true);
          for (int i = 0; i < 4; i++) Os.setenv(KEY[i], "" + look[i], true); } catch (Exception e) {}
    for (int i = 0; i < 4; i++) c.getSharedPreferences("oprek", 0).edit().putInt(KEY[i], look[i]).apply();
    c.getSharedPreferences("oprek", 0).edit().putInt("s", shadow).putInt("d", dark).apply();
  }
  Button button(Activity a, String text, View.OnClickListener l) {
    Button b = new Button(a); b.setText(text); b.setAllCaps(false); b.setTextColor(Color.WHITE);
    b.setBackgroundColor(0xAA141820); b.setMinWidth(0); b.setMinimumWidth(0); b.setOnClickListener(l);
    return b;
  }
  public void onActivityResumed(final Activity a) {
    final ViewGroup root = (ViewGroup) a.getWindow().getDecorView();
    if (root.findViewWithTag("oprek") != null) return;
    SharedPreferences p = a.getSharedPreferences("oprek", 0);
    shadow = p.getInt("s", 150); dark = p.getInt("d", 42);
    for (int i = 0; i < 4; i++) look[i] = p.getInt(KEY[i], look[i]);
    push(a);
    final LinearLayout box = new LinearLayout(a); box.setOrientation(1); box.setTag("oprek");
    final LinearLayout panel = new LinearLayout(a); panel.setOrientation(1);
    panel.setBackgroundColor(0xDD232A38); panel.setPadding(24, 16, 24, 16); panel.setVisibility(View.GONE);
    LinearLayout z = new LinearLayout(a);
    final TextView zt = label(a, "Zoom 100%");
    z.addView(button(a, "  −  ", v -> { zoom = Math.max(70, zoom - 15); zt.setText("Zoom " + zoom + "%"); push(a); }));
    z.addView(button(a, "  +  ", v -> { zoom = Math.min(400, zoom + 15); zt.setText("Zoom " + zoom + "%"); push(a); }));
    z.addView(button(a, "Reset", v -> { zoom = 100; zt.setText("Zoom 100%"); push(a); }));
    panel.addView(zt); panel.addView(z);
    slider(a, panel, "Jumlah bayangan", shadow, 400, n -> { shadow = n; push(a); });
    slider(a, panel, "Gelap bayangan", dark, 90, n -> { dark = Math.max(5, n); push(a); });
    for (int i = 0; i < 4; i++) { final int k = i;
      slider(a, panel, NAME[k], look[k], MAX[k], n -> { look[k] = Math.max(MIN[k], n); push(a); }); }
    ScrollView scroll = new ScrollView(a); scroll.addView(panel);
    panel.setVisibility(View.VISIBLE); scroll.setVisibility(View.GONE);
    box.addView(button(a, "⚙", v -> scroll.setVisibility(scroll.getVisibility() == View.GONE ? View.VISIBLE : View.GONE)),
        new LinearLayout.LayoutParams(-2, -2));
    box.addView(scroll, new LinearLayout.LayoutParams(560, -2));
    FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(-2, -2, Gravity.TOP | Gravity.LEFT);
    lp.leftMargin = 260; lp.topMargin = 90; root.addView(box, lp);
  }
  TextView label(Activity a, String s) { TextView t = new TextView(a); t.setText(s); t.setTextColor(Color.WHITE); return t; }
  interface Set { void set(int n); }
  void slider(Activity a, LinearLayout panel, final String name, int now, int max, final Set f) {
    final TextView t = label(a, name + ": " + now); SeekBar s = new SeekBar(a); s.setMax(max); s.setProgress(now);
    s.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
      public void onProgressChanged(SeekBar b, int n, boolean u) { t.setText(name + ": " + n); if (u) f.set(n); }
      public void onStartTrackingTouch(SeekBar b) {} public void onStopTrackingTouch(SeekBar b) {}
    });
    panel.addView(t); panel.addView(s);
  }
  public void onActivityCreated(Activity a, Bundle b) {} public void onActivityStarted(Activity a) {}
  public void onActivityPaused(Activity a) {} public void onActivityStopped(Activity a) {}
  public void onActivitySaveInstanceState(Activity a, Bundle b) {} public void onActivityDestroyed(Activity a) {}
}
