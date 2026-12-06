 #include <math.h>
 #include <Arduino.h>
 #include <Waveshare_ST7262_LVGL.h>
 #include <lvgl.h>
 //#include <demos/lv_demos.h>
// VERSIOION BP45
 HardwareSerial STM32Serial(1);
 lv_obj_t *lblStm;
 lv_obj_t *lblEnc;
lv_obj_t *lblPls; // PATCH-TEST
lv_obj_t *lblBtn;
lv_obj_t *lblLive;   // PATCH-LOG: biezacy stan z STM
lv_obj_t *lblLog;    // PATCH-LOG: dziennik zdarzen z STM
String liveState = "?", liveVol = "-", liveRate = "-";
String logBuf = "";
String lastLogState = "", lastLogPump = "";

 void readStm32Response();

static void cmdBtnCb(lv_event_t *e)
{
    char cmd = (char)(intptr_t)lv_event_get_user_data(e);
    STM32Serial.write(cmd);
}



#define RT_R   84 //bylo 110
#define RT_X0 40 // 520   // lewy górny róg piktogramu na ekranie
#define RT_Y0 100 // 80
#define NB     7     // liczba łopatek
#define NP     10    // punktów na łopatkę


static volatile bool pumpOn = false;
static float phase = 0;
static lv_obj_t *blade[NB];
static lv_point_t bpts[NB][NP];

static void rotorUpdate() {
  const float cx = RT_R + 10, cy = RT_R + 10;
  for (int b = 0; b < NB; b++) {
    float a0 = phase + b * 2 * M_PI / NB;
    for (int i = 0; i < NP; i++) {
      float t = (float)i / (NP - 1);
      float r = RT_R * (0.08f + 0.80f * t);
      float a = a0 + 1.1f * t;            // krzywizna łopatki
      bpts[b][i].x = cx + r * cosf(a);
      bpts[b][i].y = cy + r * sinf(a);
    }
    lv_line_set_points(blade[b], bpts[b], NP);
  }
}

static void rotorTimer(lv_timer_t *) {
  if (!pumpOn) return;
  phase += 0.12f;
  if (phase > 2 * M_PI) phase -= 2 * M_PI;
  rotorUpdate();
}

static void rotorCreate(lv_obj_t *parent) {
  static lv_point_t hous[64];
  const float cx = RT_R + 10, cy = RT_R + 10;
  int n = 0;
  // łuk od prawej strony przez dół i lewą do góry (obudowa spiralna)
  for (int d = 0; d <= 270; d += 10) {
    float a = (-d) * M_PI / 180.0f;       // start przy prawej, w górę -> lewo...
    a = (M_PI / 2 + d * M_PI / 180.0f);   // start u góry, przeciwnie do zegara
    hous[n].x = cx + RT_R * cosf(a);
    hous[n].y = cy - RT_R * sinf(a);
    n++;
  }
  // wylot: prawy punkt koła, w górę-bok, do góry
  hous[n++] = {(lv_coord_t)(cx + RT_R), (lv_coord_t)cy};
  hous[n++] = {(lv_coord_t)(cx + RT_R + 38), (lv_coord_t)cy};
  hous[n++] = {(lv_coord_t)(cx + RT_R + 38), (lv_coord_t)(cy - RT_R)};
  hous[n++] = {(lv_coord_t)cx, (lv_coord_t)(cy - RT_R)};

  lv_obj_t *h = lv_line_create(parent);
  lv_line_set_points(h, hous, n);
  lv_obj_set_pos(h, RT_X0, RT_Y0);
  lv_obj_set_style_line_width(h, 3, 0);
  lv_obj_set_style_line_color(h, lv_color_white(), 0);

  for (int b = 0; b < NB; b++) {
    blade[b] = lv_line_create(parent);
    lv_obj_set_pos(blade[b], RT_X0, RT_Y0);
    lv_obj_set_style_line_width(blade[b], 6, 0);
    lv_obj_set_style_line_color(blade[b], lv_color_white(), 0);
    lv_obj_set_style_line_rounded(blade[b], true, 0);
  }
  rotorUpdate();
  lv_timer_create(rotorTimer, 33, NULL);
}



/* PATCH-UI: styl "glass" przycisku (gradient, zielony pasek, stan wcisniety) */
__attribute__((unused)) static void styleGlassBtn(lv_obj_t *b)
{
  lv_obj_set_style_radius(b, 12, 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(0x7A7A7A), 0);
  lv_obj_set_style_bg_grad_color(b, lv_color_hex(0x000000), 0);
  lv_obj_set_style_bg_grad_dir(b, LV_GRAD_DIR_VER, 0);
  lv_obj_set_style_bg_main_stop(b, 0, 0);
  lv_obj_set_style_bg_grad_stop(b, 140, 0);
  lv_obj_set_style_border_width(b, 1, 0);
  lv_obj_set_style_border_color(b, lv_color_hex(0x202020), 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_set_style_text_color(b, lv_color_white(), 0);

  lv_obj_set_style_bg_color(b, lv_color_hex(0x3A3A3A), LV_STATE_PRESSED);
  lv_obj_set_style_bg_grad_color(b, lv_color_hex(0x000000), LV_STATE_PRESSED);
  lv_obj_set_style_translate_y(b, 1, LV_STATE_PRESSED);

  lv_obj_t *band = lv_obj_create(b);
  lv_obj_remove_style_all(band);
  lv_obj_set_size(band, 12, LV_PCT(100));
  lv_obj_align(band, LV_ALIGN_RIGHT_MID, -14, 0);
  lv_obj_set_style_bg_opa(band, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(band, lv_color_hex(0x7CFF4A), 0);
  lv_obj_set_style_bg_grad_color(band, lv_color_hex(0x1E9A12), 0);
  lv_obj_set_style_bg_grad_dir(band, LV_GRAD_DIR_VER, 0);
  lv_obj_clear_flag(band, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_clear_flag(band, LV_OBJ_FLAG_SCROLLABLE);
}

/* ===== PATCH-ETAP4: glowny ekran dozownika ===== */
LV_FONT_DECLARE(lib_bold_72);
LV_FONT_DECLARE(lib_bold_48);
LV_FONT_DECLARE(lib_bold_32);
LV_FONT_DECLARE(lib_bold_20);

#define UI_MAXD 6

static lv_obj_t *uiBar, *uiBarLbl, *uiVol, *uiRate, *uiSes, *uiTot;
static lv_obj_t *uiTile[UI_MAXD], *uiTileLbl[UI_MAXD];
static int      uiStateIdx = -1;
static int      doseN = 4, selDose = 0;
static uint32_t doseDl[UI_MAXD] = {50, 100, 200, 500, 100, 100};
static uint32_t volMl = 0, tgtMl = 0, rateX10 = 0, sesMl = 0, totMl = 0;
static bool     cfgOk = false, linkOk = false;
static uint32_t lastRx = 0;

static void fmtDl(char *o, size_t n, uint32_t dl)
{
  snprintf(o, n, "%lu,%lu", (unsigned long)(dl / 10U), (unsigned long)(dl % 10U));
}

static uint32_t mlToDl(uint32_t ml) { return (ml + 50U) / 100U; }

static lv_obj_t *uiMkLabel(lv_obj_t *p, const lv_font_t *f, uint32_t col, const char *txt, lv_coord_t x, lv_coord_t y)
{
  lv_obj_t *l = lv_label_create(p);
  lv_obj_set_style_text_font(l, f, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(col), 0);
  lv_label_set_text(l, txt);
  lv_obj_set_pos(l, x, y);
  return l;
}

static void uiBarSet(const char *txt, uint32_t bg, uint32_t fg)
{
  lv_obj_set_style_bg_color(uiBar, lv_color_hex(bg), 0);
  lv_obj_set_style_text_color(uiBarLbl, lv_color_hex(fg), 0);
  lv_label_set_text(uiBarLbl, txt);
  lv_obj_center(uiBarLbl);
}

static void uiState()
{
  static const char *const nm[4] = {"GOTOWA", "DOZOWANIE", "PAUZA", "ALARM: BRAK PRZEPŁYWU"};
  static const uint32_t bg[4] = {0x2E9E2E, 0x1E6FD9, 0xF2B600, 0xD32F2F};
  if (uiStateIdx < 0 || uiStateIdx > 3) return;
  uiBarSet(nm[uiStateIdx], bg[uiStateIdx], uiStateIdx == 2 ? 0x101820 : 0xFFFFFF);
}

static void uiVolSet()
{
  char a[16], b[16], t[48];
  fmtDl(a, sizeof(a), mlToDl(volMl));
  fmtDl(b, sizeof(b), mlToDl(tgtMl));
  snprintf(t, sizeof(t), "%s / %s l", a, b);
  lv_label_set_text(uiVol, t);
}

static void uiRateSet()
{
  char t[48];
  snprintf(t, sizeof(t), "Przepływ: %lu,%lu l/min", (unsigned long)(rateX10 / 10U), (unsigned long)(rateX10 % 10U));
  lv_label_set_text(uiRate, t);
}

static void uiSesSet()
{
  char a[16], t[48];
  fmtDl(a, sizeof(a), mlToDl(sesMl));
  snprintf(t, sizeof(t), "Sesja: %s l", a);
  lv_label_set_text(uiSes, t);
}

static void uiTotSet()
{
  char a[16], t[48];
  fmtDl(a, sizeof(a), mlToDl(totMl));
  snprintf(t, sizeof(t), "Razem: %s l", a);
  lv_label_set_text(uiTot, t);
}

static void uiTiles()
{
  const int gap = 12;
  int w = (760 - gap * (doseN - 1)) / doseN;
  for (int i = 0; i < UI_MAXD; i++) {
    if (i >= doseN) { lv_obj_add_flag(uiTile[i], LV_OBJ_FLAG_HIDDEN); continue; }
    char a[16], t[24];
    bool sel = (i == selDose);
    lv_obj_clear_flag(uiTile[i], LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_size(uiTile[i], w, 110);
    lv_obj_set_pos(uiTile[i], 20 + i * (w + gap), 350);
    lv_obj_set_style_bg_color(uiTile[i], lv_color_hex(sel ? 0x2B5A8C : 0x1F2A36), 0);
    lv_obj_set_style_border_width(uiTile[i], sel ? 5 : 2, 0);
    lv_obj_set_style_border_color(uiTile[i], lv_color_hex(sel ? 0xFFFFFF : 0x3A4A5C), 0);
    fmtDl(a, sizeof(a), doseDl[i]);
    snprintf(t, sizeof(t), "%s l", a);
    lv_label_set_text(uiTileLbl[i], t);
    lv_obj_align(uiTileLbl[i], LV_ALIGN_CENTER, 0, 10);
  }
}

static void uiBuild(lv_obj_t *parent)
{
  uiBar = lv_obj_create(parent);
  lv_obj_remove_style_all(uiBar);
  lv_obj_set_size(uiBar, 800, 72);
  lv_obj_set_pos(uiBar, 0, 0);
  lv_obj_set_style_bg_opa(uiBar, LV_OPA_COVER, 0);
  lv_obj_clear_flag(uiBar, LV_OBJ_FLAG_SCROLLABLE);
  uiBarLbl = lv_label_create(uiBar);
  lv_obj_set_style_text_font(uiBarLbl, &lib_bold_48, 0);
  uiBarSet("ŁĄCZENIE Z STM...", 0x444444, 0xFFFFFF);

  uiVol  = uiMkLabel(parent, &lib_bold_72, 0xFFFFFF, "0,0 / 0,0 l", 300, 100);
  uiRate = uiMkLabel(parent, &lib_bold_32, 0x9FD3FF, "Przepływ: 0,0 l/min", 300, 205);
  uiSes  = uiMkLabel(parent, &lib_bold_32, 0xFFFFFF, "Sesja: 0,0 l", 300, 250);
  uiTot  = uiMkLabel(parent, &lib_bold_32, 0xFFFFFF, "Razem: 0,0 l", 300, 295);

  for (int i = 0; i < UI_MAXD; i++) {
    char cap[16];
    uiTile[i] = lv_obj_create(parent);
    lv_obj_remove_style_all(uiTile[i]);
    lv_obj_set_style_radius(uiTile[i], 14, 0);
    lv_obj_set_style_bg_opa(uiTile[i], LV_OPA_COVER, 0);
    lv_obj_clear_flag(uiTile[i], LV_OBJ_FLAG_SCROLLABLE);
    snprintf(cap, sizeof(cap), "DOZA %d", i + 1);
    uiMkLabel(uiTile[i], &lib_bold_20, 0xB0BEC5, cap, 10, 6);
    uiTileLbl[i] = uiMkLabel(uiTile[i], &lib_bold_48, 0xFFFFFF, "--", 0, 0);
  }
  uiTiles();
}

static void uiHandleLine(const char *s)
{
  char *e = NULL;
  if (!strncmp(s, "STATE=", 6)) {
    const char *v = s + 6;
    int k = -1;
    if (!strcmp(v, "READY")) k = 0;
    else if (!strcmp(v, "RUN")) k = 1;
    else if (!strcmp(v, "PAUSE")) k = 2;
    else if (!strcmp(v, "ALARM")) k = 3;
    if (k >= 0) {
      pumpOn = (k == 1);
      if (k != uiStateIdx) { uiStateIdx = k; uiState(); }
    }
  } else if (!strncmp(s, "VOL=", 4)) {
    uint32_t a = strtoul(s + 4, &e, 10);
    if (e && *e == ',') {
      uint32_t b = strtoul(e + 1, NULL, 10);
      if (a != volMl || b != tgtMl) { volMl = a; tgtMl = b; uiVolSet(); }
    }
  } else if (!strncmp(s, "RATE=", 5)) {
    uint32_t r = strtoul(s + 5, NULL, 10);
    if (r != rateX10) { rateX10 = r; uiRateSet(); }
  } else if (!strncmp(s, "SEL=", 4)) {
    int k = atoi(s + 4);
    if (k >= 0 && k < doseN && k != selDose) { selDose = k; uiTiles(); }
  } else if (!strncmp(s, "SES=", 4)) {
    sesMl = strtoul(s + 4, NULL, 10);
    uiSesSet();
  } else if (!strncmp(s, "TOT=", 4)) {
    totMl = strtoul(s + 4, NULL, 10);
    uiTotSet();
  } else if (!strncmp(s, "CFG=", 4)) {
    /* CFG=<n>;<d0>,<d1>,..;<sel>;<imp/l x1000>;<razem ml>;<nv ok> */
    const char *p = s + 4;
    long n = strtol(p, &e, 10);
    if (!e || *e != ';' || n < 1 || n > UI_MAXD) return;
    p = e + 1;
    uint32_t d[UI_MAXD];
    int cnt = 0;
    while (cnt < n) {
      d[cnt++] = strtoul(p, &e, 10);
      p = e;
      if (cnt < n) { if (*p != ',') return; p++; }
    }
    if (*p != ';') return;
    p++;
    long sel = strtol(p, &e, 10);
    p = e;
    if (*p != ';') return;
    p++;
    (void)strtoul(p, &e, 10);
    p = e;
    if (*p != ';') return;
    p++;
    uint32_t tot = strtoul(p, NULL, 10);
    doseN = (int)n;
    for (int i = 0; i < doseN; i++) doseDl[i] = d[i];
    selDose = (sel >= 0 && sel < n) ? (int)sel : 0;
    totMl = tot;
    cfgOk = true;
    uiTiles();
    uiTotSet();
  }
}

static void uiLinkCheck()
{
  if (linkOk && (uint32_t)(millis() - lastRx) > 4000UL) {
    linkOk = false;
    uiStateIdx = -1;
    pumpOn = false;
    cfgOk = false;
    lvgl_port_lock(-1);
    uiBarSet("BRAK POŁĄCZENIA", 0x444444, 0xFFFFFF);
    lvgl_port_unlock();
  }
}
/* ===== KONIEC PATCH-ETAP4 ===== */

void setup()
{
    Serial.begin(115200);
    delay(2000);

    Serial.printf("PSRAM total: %u bytes\n", (unsigned)ESP.getPsramSize());
    Serial.println("Initialize display and touchscreen");
    lcd_init();

    Serial.println("Create UI");

    lvgl_port_lock(-1);

    //lv_demo_widgets();
    
    lv_obj_set_style_bg_color(lv_scr_act(), lv_color_hex(0x101820), 0);
    lv_obj_set_style_bg_opa(lv_scr_act(), LV_OPA_COVER, 0);
    lv_obj_clean(lv_scr_act());

    rotorCreate(lv_layer_top());

    uiBuild(lv_layer_top());

    lvgl_port_unlock();

    STM32Serial.begin(115200, SERIAL_8N1, 44, 43);
}

void loop()
{
    static uint32_t lastPing = 0;

    if (!cfgOk && millis() - lastPing > 1500)
    {
        lastPing = millis();
        STM32Serial.print("GET\n");
    }
    uiLinkCheck();

    readStm32Response();
    delay(10);
}

// PATCH-LOG: aktualizacja podgladu (wywolywane pod lvgl_port_lock)
static void uiTap(const String &r)
{
    bool log = true;

    if (r.startsWith("STATE=")) {
        liveState = r.substring(6);
        log = (liveState != lastLogState);
        lastLogState = liveState;
    } else if (r.startsWith("VOL=")) {
        liveVol = r.substring(4);
        log = false;
    } else if (r.startsWith("RATE=")) {
        long v = r.substring(5).toInt();
        liveRate = String(v / 10) + "." + String(v % 10) + " l/min";
        log = false;
    } else if (r.startsWith("PUMP=")) {
        String v = r.substring(5);
        log = (v != lastLogPump);
        lastLogPump = v;
    } else if (r.startsWith("PLS=") || r.startsWith("BM=") || r.startsWith("FLOW=") || r.startsWith("PONG")) {
        log = false;
    }

    String live = "STAN: " + liveState + "\nVOL: " + liveVol + " ml\nPRZEPLYW: " + liveRate;
    lv_label_set_text(lblLive, live.c_str());

    if (log) {
        logBuf += r + "\n";
        int n = 0;
        for (int i = 0; i < (int)logBuf.length(); i++) if (logBuf[i] == '\n') n++;
        while (n > 13) {
            int p = logBuf.indexOf('\n');
            if (p < 0) break;
            logBuf = logBuf.substring(p + 1);
            n--;
        }
        lv_label_set_text(lblLog, logBuf.c_str());
    }
}

void readStm32Response()
{
    static String response = "";

    while (STM32Serial.available())
    {
        char c = STM32Serial.read();

        if (c == '\n')
        {
            response.trim();

            if (response.length() > 0)
            {
                lastRx = millis();
                linkOk = true;
                lvgl_port_lock(-1);
                uiHandleLine(response.c_str());
                lvgl_port_unlock();
            }
            response = "";
        }
        else if (c != '\r')
        {
            if (response.length() < 120) response += c;
        }
    }
}
