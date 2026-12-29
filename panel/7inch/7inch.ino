 #include <math.h>
 #include <Arduino.h>
 #include <Waveshare_ST7262_LVGL.h>
 #include <lvgl.h>
 //#include <demos/lv_demos.h>
// VERSIOION BP477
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
static int      actDose = -1;   /* dawka, ktora teraz pompuje (-1 = brak) */
static uint32_t doseDl[UI_MAXD] = {50, 100, 200, 500, 100, 100};
static uint32_t volMl = 0, tgtMl = 0, rateX10 = 0, sesMl = 0, totMl = 0;
static bool     cfgOk = false, linkOk = false;
static bool     setNoPin = true, setTouchDose = false, setScrBtn = false;
static int      doseEditIdx = -1;
static int      doseWait = -1;
static uint32_t doseWaitT0 = 0;
static String   dbgLine = "";
static uint32_t rxdB = 0, rxdB0 = 0, rxdOre = 0;
static String   rxA = "", rxH = "";
static bool     dbgHold = false;
static uint32_t doseWaitVal = 0;
static int      doseWaitTry = 0;
static lv_obj_t *btnStartUi = NULL, *btnStopUi = NULL;
static lv_obj_t *doseBtn[UI_MAXD];
static void tileCb(lv_event_t *e);
static void scrStartCb(lv_event_t *e);
static void scrStopCb(lv_event_t *e);
static void scrSync();
static void dosePageRefresh();
static void setToastShow(const char *t);
static uint32_t lastRx = 0;
static uint32_t kImpMilli = 0;   /* impulsy / litr x1000 */
static lv_obj_t *cmpValLbl = NULL;
static lv_obj_t *swCmpAuto = NULL;
static uint32_t cmpMl = 0;
static bool cmpAuto = false;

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
  if (actDose >= 0 && tgtMl > 0) snprintf(t, sizeof(t), "%s / %s l", a, b);
  else snprintf(t, sizeof(t), "%s l", a);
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
    bool sel = (i == actDose);
    lv_obj_clear_flag(uiTile[i], LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_size(uiTile[i], w, 110);
    lv_obj_set_pos(uiTile[i], 20 + i * (w + gap), 350); //bylo 350
    lv_obj_set_style_bg_color(uiTile[i], lv_color_hex(sel ? 0x2B5A8C : 0x1F2A36), 0);
    lv_obj_set_style_border_width(uiTile[i], sel ? 5 : 2, 0);
    lv_obj_set_style_border_color(uiTile[i], lv_color_hex(sel ? 0xFFFFFF : 0x3A4A5C), 0);

    if (cfgOk) { fmtDl(a, sizeof(a), doseDl[i]); snprintf(t, sizeof(t), "%s l", a); }
    else snprintf(t, sizeof(t), "--");
    lv_label_set_text(uiTileLbl[i], t);
    lv_obj_align(uiTileLbl[i], LV_ALIGN_CENTER, 0, 10);
  }
}

static void tileCb(lv_event_t *e)
{
  int i = (int)(intptr_t)lv_event_get_user_data(e);
  // lv_obj_set_style_bg_color(uiTile[i], lv_color_hex(0xFF0000), 0);
  if (!cfgOk || !setTouchDose || uiStateIdx != 0) return;
  STM32Serial.print("DOSE=" + String(i) + "\n");
}



static void scrStartCb(lv_event_t *e)
{
  (void)e;
  if (uiStateIdx == 0) STM32Serial.print("START\n");
}

static void scrStopCb(lv_event_t *e)
{
  (void)e;
  if (uiStateIdx == 1 || uiStateIdx == 2 || uiStateIdx == 3) STM32Serial.print("STOP\n");
}

static void scrSync()
{
  if (!btnStartUi || !btnStopUi) return;
  if (setScrBtn) { lv_obj_clear_flag(btnStartUi, LV_OBJ_FLAG_HIDDEN); lv_obj_clear_flag(btnStopUi, LV_OBJ_FLAG_HIDDEN); }
  else { lv_obj_add_flag(btnStartUi, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(btnStopUi, LV_OBJ_FLAG_HIDDEN); }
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
    lv_obj_add_flag(uiTile[i], LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(uiTile[i], tileCb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
  }
  uiTiles();

 
  btnStartUi = lv_btn_create(parent);
  lv_obj_set_pos(btnStartUi, 650, 110); lv_obj_set_size(btnStartUi, 130, 56);
  lv_obj_add_event_cb(btnStartUi, scrStartCb, LV_EVENT_CLICKED, NULL);
  lv_obj_t *ls = lv_label_create(btnStartUi); lv_label_set_text(ls, "START"); lv_obj_center(ls);

  btnStopUi = lv_btn_create(parent);
  lv_obj_set_pos(btnStopUi, 650, 180); lv_obj_set_size(btnStopUi, 130, 56);
  lv_obj_add_event_cb(btnStopUi, scrStopCb, LV_EVENT_CLICKED, NULL);
  lv_obj_t *lx = lv_label_create(btnStopUi); lv_label_set_text(lx, "STOP"); lv_obj_center(lx);
  scrSync();
}

/* ===== ZEGAR: TIME=RRRR-MM-DD GG:MM:SS z STM ===== */
static lv_obj_t *uiClk = NULL, *uiDat = NULL;

static void uiClockSet(const char *v)
{
  if (!uiClk) {
    uiClk = uiMkLabel(lv_layer_top(), &lib_bold_32, 0x9FD3FF, "--:--:--", 620, 295);
    uiDat = uiMkLabel(lv_layer_top(), &lib_bold_20, 0xB0BEC5, "", 620, 328);
  }
  if (strlen(v) >= 19 && v[4] == '-' && v[7] == '-' && v[13] == ':' && v[16] == ':') {
    char t[12], d[16];
    snprintf(t, sizeof(t), "%.8s", v + 11);
    snprintf(d, sizeof(d), "%.2s.%.2s.%.4s", v + 8, v + 5, v);
    lv_label_set_text(uiClk, t);
    lv_label_set_text(uiDat, d);
  } else {
    lv_label_set_text(uiClk, "--:--:--");
    lv_label_set_text(uiDat, "");
  }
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
  } else if (!strncmp(s, "ACT=", 4)) {
    int k = atoi(s + 4);
    if (k < -1 || k >= doseN) k = -1;
    if (k != actDose) { actDose = k; uiTiles(); uiVolSet(); }
  } else if (!strncmp(s, "SEL=", 4)) {
    int k = atoi(s + 4);
    if (k >= 0 && k < doseN && k != selDose) { selDose = k; uiTiles(); }
  } else if (!strncmp(s, "RXA=", 4)) {
    rxA = String(s + 4);
  } else if (!strncmp(s, "RXH=", 4)) {
    rxH = String(s + 4);
  } else if (!strncmp(s, "RXD=", 4)) {
    char *e4 = NULL;
    rxdB = strtoul(s + 4, &e4, 10);
    if (e4 && *e4 == ',') { e4 = strchr(e4 + 1, ','); if (e4) rxdOre = strtoul(e4 + 1, NULL, 10); }
  } else if (!strncmp(s, "RX=", 3) || !strncmp(s, "ACK=", 4)) {
    dbgLine = String(s);
  } else if (!strncmp(s, "ERR=", 4)) {
    dbgLine = String(s);
    if (!strncmp(s + 4, "BUSY", 4)) setToastShow("STM zajęty - nie zapisano");
    else if (!strncmp(s + 4, "NVWRITE", 7)) setToastShow("BŁĄD ZAPISU W STM!");
    else if (!strncmp(s + 4, "ARG", 3)) setToastShow("Błędna wartość");
    doseWait = -1;
  } else if (!strncmp(s, "SES=", 4)) {
    sesMl = strtoul(s + 4, NULL, 10);
    uiSesSet();
  } else if (!strncmp(s, "TOT=", 4)) {
    totMl = strtoul(s + 4, NULL, 10);
    uiTotSet();
  } else if (!strncmp(s, "CMP=", 4)) {
    char* p = (char*)s + 4;
    char* e2 = NULL;
    unsigned long v = strtoul(p, &e2, 10);
    if (e2 && *e2 == ',') {
      int en = atoi(e2 + 1);
      char* e3 = strchr(e2 + 1, ',');
      int au = e3 ? atoi(e3 + 1) : 0;
      cmpMl = v;
      cmpAuto = (au != 0);
      if (cmpValLbl) {
        char t[24];
        snprintf(t, sizeof(t), "%lu ml", cmpMl);
        lv_label_set_text(cmpValLbl, t);
      }
      if (swCmpAuto) {
        if (cmpAuto) lv_obj_add_state(swCmpAuto, LV_STATE_CHECKED);
        else lv_obj_clear_state(swCmpAuto, LV_STATE_CHECKED);
      }
    }
  }
  else if (!strncmp(s, "TIME=", 5)) {
    uiClockSet(s + 5);
  }
  else if (!strncmp(s, "CFG=", 4)) {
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
    kImpMilli = strtoul(p, &e, 10);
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
    if (doseWait >= 0 && doseDl[doseWait] == doseWaitVal) {
      const char *q = strchr(p, ';');
      bool nvOk = !q || atoi(q + 1) != 0;
      doseWait = -1;
      setToastShow(nvOk ? "Doza zapisana w STM" : "UWAGA: PAMIĘĆ STM WYŁĄCZONA");
    }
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
    uiTiles();
    uiBarSet("BRAK POŁĄCZENIA", 0x444444, 0xFFFFFF);
    if (uiClk) { lv_label_set_text(uiClk, "--:--:--"); lv_label_set_text(uiDat, ""); }
    lvgl_port_unlock();
  }
}
/* ===== KONIEC PATCH-ETAP4 ===== */

/* ===== PATCH-ETAP5A: zebatka, PIN, menu ustawien ===== */
#include <Preferences.h>

#define PIN_MASTER   "7391"      /* awaryjny kod - zawsze wpuszcza do ustawien */
#define SET_IDLE_MS  60000UL     /* powrot z ustawien po bezczynnosci */
#define FW_ESP_TXT   "Ekran: etap 5A"

enum { PG_MENU = 0, PG_PIN, PG_PASS, PG_DOSE, PG_SW, PG_CMP, PG_COUNT };

static Preferences prefs;
static String   setPin = "1234";
static bool     setOpen = false;
static int      setCur = PG_MENU;
static uint32_t setLastAct = 0, toastT0 = 0;
static lv_obj_t *gearBtn = NULL, *setRoot = NULL, *setTitle = NULL, *setBackLbl = NULL, *setToast = NULL;
static lv_obj_t *setPage[PG_COUNT];
static lv_obj_t *swNoPin = NULL, *swTouch = NULL, *swScr = NULL;
static lv_obj_t *pinMsg = NULL, *pinDots = NULL;
static String   pinBuf = "", pinNew = "";
static int      pinModeUi = 0;   /* 0 = weryfikacja, 1 = nowy PIN, 2 = powtorz nowy */

static void setLoad()
{
  prefs.begin("dozownik", false);
  setPin       = String(prefs.getString("pin", "1234").c_str());
  setNoPin     = prefs.getBool("nopin", true);
  setTouchDose = prefs.getBool("tdose", false);
  setScrBtn    = prefs.getBool("sbtn", false);
  if (setPin.length() != 4) setPin = "1234";
}

static void setToastShow(const char *t)
{
  if (!setToast) return;
  lv_label_set_text(setToast, t);
  lv_obj_clear_flag(setToast, LV_OBJ_FLAG_HIDDEN);
  toastT0 = millis();
}

static void setSyncOne(lv_obj_t *sw, bool on)
{
  if (!sw) return;
  if (on) lv_obj_add_state(sw, LV_STATE_CHECKED);
  else    lv_obj_clear_state(sw, LV_STATE_CHECKED);
}

static void setShow(int pg)
{
  static const char *const tt[PG_COUNT] = {"USTAWIENIA", "PODAJ PIN", "HASŁO", "DOZY", "PRZEŁĄCZNIKI", "KOMPENSACJA"};
  if (!setRoot) return;
  for (int i = 0; i < PG_COUNT; i++) lv_obj_add_flag(setPage[i], LV_OBJ_FLAG_HIDDEN);
  lv_obj_clear_flag(setPage[pg], LV_OBJ_FLAG_HIDDEN);
  lv_label_set_text(setTitle, tt[pg]);
  lv_label_set_text(setBackLbl, pg == PG_MENU ? "ZAMKNIJ" : "WSTECZ");
  lv_obj_center(setBackLbl);
  setCur = pg;
  setLastAct = millis();
  setSyncOne(swNoPin, setNoPin);
  setSyncOne(swTouch, setTouchDose);
  setSyncOne(swScr, setScrBtn); setSyncOne(swCmpAuto, cmpAuto);
}

static void setClose()
{
  if (setRoot) { lv_obj_del_async(setRoot); setRoot = NULL; }
  setTitle = NULL; setBackLbl = NULL; setToast = NULL; pinMsg = NULL; pinDots = NULL;
  swNoPin = NULL; swTouch = NULL; swScr = NULL;
  setOpen = false;
  pinBuf = ""; pinNew = "";
}

static void pinDraw()
{
  String t;
  bool mask = (pinModeUi == 0 || pinModeUi == 1 || pinModeUi == 2);

  if (mask) {
    for (int i = 0; i < 4; i++) {
      t += (i < (int)pinBuf.length()) ? "* " : "- ";
    }
  } else {
    t = pinBuf;
    if (pinModeUi == 5 || pinModeUi == 6) {   /* PATCH-ZEGAR */
      String o = (pinModeUi == 5) ? "--.--.--" : "--:--";
      int k = 0;
      for (int i = 0; i < (int)o.length() && k < (int)pinBuf.length(); i++) if (o[i] == '-') o.setCharAt(i, pinBuf[k++]);
      t = o;
    } else
    if (!t.length()) t = "-";
  }

  if (pinDots) lv_label_set_text(pinDots, t.c_str());
}


static void pinStart(int mode)
{
  char tt[80];
  pinModeUi = mode;
  pinBuf = "";

  if (mode == 1) pinNew = "";

  setShow(PG_PIN);

  if (mode == 3) {
    snprintf(tt, sizeof(tt), "DOZA %d", doseEditIdx + 1);
    lv_label_set_text(setTitle, tt);
    lv_label_set_text(pinMsg, "Podaj litry: 0,1 .. 6553,5");
  } else if (mode == 5) {                       /* PATCH-ZEGAR */
    lv_label_set_text(setTitle, "DATA");
    lv_label_set_text(pinMsg, "Wpisz DDMMRR, np. 111226");
  } else if (mode == 6) {
    lv_label_set_text(setTitle, "GODZINA");
    lv_label_set_text(pinMsg, "Wpisz GGMM, np. 1405");
  } else if (mode == 4) {
    lv_label_set_text(setTitle, "PRZEPŁYWOMIERZ");
    snprintf(tt, sizeof(tt), "Teraz: %lu,%03lu imp/l (1,000..1000000,000)",
             (unsigned long)(kImpMilli / 1000U),
             (unsigned long)(kImpMilli % 1000U));
    lv_label_set_text(pinMsg, tt);
  } else {
    lv_label_set_text(setTitle, mode == 0 ? "PODAJ PIN" : "NOWY PIN");
    lv_label_set_text(pinMsg, mode == 0 ? "Wpisz 4 cyfry" : (mode == 1 ? "Wpisz nowy PIN" : "Powtórz nowy PIN"));
  }

  pinDraw();
}


static String pinYmdHold;   /* PATCH-ZEGAR */

static void pinDone()
{
  if (pinModeUi == 0) {
    if (strcmp(pinBuf.c_str(), setPin.c_str()) == 0 || strcmp(pinBuf.c_str(), PIN_MASTER) == 0) {
      pinBuf = "";
      pinDraw();
      setShow(PG_MENU);
      return;
    }

    lv_label_set_text(pinMsg, "Błędny PIN");

  } else if (pinModeUi == 5) {                  /* PATCH-ZEGAR: data DDMMRR */
    int dd = pinBuf.substring(0, 2).toInt(), mo = pinBuf.substring(2, 4).toInt(), yy = pinBuf.substring(4, 6).toInt();
    static const int md[12] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (yy >= 26 && mo >= 1 && mo <= 12 && dd >= 1 && dd <= md[mo - 1] && !(mo == 2 && dd == 29 && (yy % 4) != 0)) {
      char b[12];
      snprintf(b, sizeof(b), "%02d%02d%02d", yy, mo, dd);
      pinYmdHold = b;
      pinStart(6);
      return;
    }
    lv_label_set_text(pinMsg, "Błędna data");
  } else if (pinModeUi == 6) {                  /* godzina GGMM */
    int hh = pinBuf.substring(0, 2).toInt(), mi = pinBuf.substring(2, 4).toInt();
    if (hh <= 23 && mi <= 59 && pinYmdHold.length() == 6) {
      char b[24];
      snprintf(b, sizeof(b), "%02d%02d", hh, mi);
      STM32Serial.print("SETT=" + pinYmdHold + String(b) + "\n");
      pinBuf = "";
      pinDraw();
      setShow(PG_MENU);
      setToastShow("Zegar ustawiony");
      return;
    }
    lv_label_set_text(pinMsg, "Błędna godzina");
  } else if (pinModeUi == 3) {
    String s = pinBuf;
    s.replace(",", ".");

    double lit = s.toDouble();
    long dl = (long)(lit * 10.0 + 0.5);

    if (lit > 0.0 && dl >= 1 && dl <= 65535) {
      STM32Serial.print("SETD=" + String(doseEditIdx) + "," + String(dl) + "\n");
      doseWait = doseEditIdx; doseWaitVal = (uint32_t)dl; dbgLine = "brak odpowiedzi"; rxdB0 = rxdB; dbgHold = false; doseWaitTry = 1; doseWaitT0 = millis();
      setShow(PG_DOSE);
      setToastShow("Zapisuję w STM...");
      return;
    }

    lv_label_set_text(pinMsg, "Zła wartość");

  } else if (pinModeUi == 4) {
    String s = pinBuf;
    s.replace(",", ".");
    double imp = s.toDouble();
    if (imp >= 1.0 && imp <= 1000000.0) {
      long milli = (long)(imp * 1000.0 + 0.5);
      if (milli >= 1000 && milli <= 1000000000L) {
        char cmd[32];
        snprintf(cmd, sizeof(cmd), "SETK=%ld\n", milli);
        STM32Serial.print(cmd);
        kImpMilli = (uint32_t)milli;
        setShow(PG_MENU);
        setToastShow("Kalibracja zapisana");
        return;
      }
    }
    lv_label_set_text(pinMsg, "Zła wartość (1,000..1000000,000)");

  } else if (pinModeUi == 1) {
    pinNew = pinBuf;
    pinModeUi = 2;
    lv_label_set_text(pinMsg, "Powtórz nowy PIN");

  } else {
    if (strcmp(pinBuf.c_str(), pinNew.c_str()) == 0) {
      setPin = pinNew;
      prefs.putString("pin", setPin);
      pinBuf = "";
      pinDraw();
      setShow(PG_PASS);
      setToastShow("PIN zmieniony");
      return;
    }

    pinModeUi = 1;
    lv_label_set_text(pinMsg, "PIN się różni. Od nowa");
  }

  pinBuf = "";
  pinDraw();
}


static void pinKeyCb(lv_event_t *e)
{
  int k = (int)(intptr_t)lv_event_get_user_data(e);
  setLastAct = millis();

  if (k == 10) {
    if (pinBuf.length()) pinBuf = pinBuf.substring(0, pinBuf.length() - 1);

  } else if (k == 11) {
    if (pinModeUi == 5 || pinModeUi == 6) {   /* PATCH-ZEGAR */
      if ((int)pinBuf.length() == (pinModeUi == 5 ? 6 : 4)) { pinDone(); return; }
    } else if (pinModeUi == 3 || pinModeUi == 4) {
      if (pinBuf.length()) {
        pinDone();
        return;
      }
    } else if (pinBuf.length() == 4) {
      pinDone();
      return;
    }

  } else if (k == 12) {
    if ((pinModeUi == 3 || pinModeUi == 4) && pinBuf.indexOf(',') < 0 && pinBuf.length() < 11) {
      pinBuf += ',';
    }

  } else {
    int maxLen = (pinModeUi == 5) ? 6 : (pinModeUi == 6) ? 4 : (pinModeUi == 4) ? 11 : (pinModeUi == 3) ? 7 : 4;

    if ((int)pinBuf.length() < maxLen) {
      pinBuf += (char)('0' + k);
    }

    if (pinModeUi == 0 || pinModeUi == 1 || pinModeUi == 2) {
      if (pinBuf.length() == 4) {
        pinDone();
        return;
      }
    }
  }

  pinDraw();
}


static void setBackCb(lv_event_t *e)
{
  (void)e;
  setLastAct = millis();
  if (setCur == PG_MENU) setClose();
  else if (setCur == PG_DOSE) setShow(PG_MENU);
  else if (setCur == PG_PIN) {
    if (pinModeUi == 0) setClose();
    else if (pinModeUi == 3) { doseEditIdx = -1; setShow(PG_DOSE); }
    else if (pinModeUi == 5 || pinModeUi == 6) setShow(PG_MENU);   /* PATCH-ZEGAR */
    else setShow(PG_PASS);
  }
  else setShow(PG_MENU);
}

static void setMenuCb(lv_event_t *e)
{
  int i = (int)(intptr_t)lv_event_get_user_data(e);
  setLastAct = millis();
  if (i == 0) { dosePageRefresh(); setShow(PG_DOSE); }
  else if (i == 3) { STM32Serial.print("RSES\n"); setToastShow("Sesja wyzerowana"); }
  else if (i == 4) { STM32Serial.print("RTOT\n"); setToastShow("Razem wyzerowane"); }
  else if (i == 5) setShow(PG_SW);
  else if (i == 6) setShow(PG_PASS);
  else if (i == 8) pinStart(5);   /* PATCH-ZEGAR */
  else if (i == 7) setToastShow(FW_ESP_TXT); else if (i == 2) setShow(PG_CMP); else if (i == 1) pinStart(4); else setToastShow("Ta opcja będzie w następnym etapie");
}

static void passChangeCb(lv_event_t *e)
{
  (void)e;
  setLastAct = millis();
  pinStart(1);
}

static void setSwCb(lv_event_t *e)
{
  int id = (int)(intptr_t)lv_event_get_user_data(e);
  bool on = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
  setLastAct = millis();
  if (id == 0)      { setNoPin = on;     prefs.putBool("nopin", on); }
  else if (id == 1) { setTouchDose = on; prefs.putBool("tdose", on); }
  else if (id == 2) { setScrBtn = on;    prefs.putBool("sbtn", on); }
}

static void doseSelCb(lv_event_t *e)
{
  int i = (int)(intptr_t)lv_event_get_user_data(e);
  if (i < 0 || i >= doseN) return;
  doseEditIdx = i;
  pinStart(3);
}

static void dosePageRefresh()
{
  char a[16], tt[24];
  for (int i = 0; i < UI_MAXD; i++) {
    if (!doseBtn[i]) continue;
    if (i >= doseN) { lv_obj_add_flag(doseBtn[i], LV_OBJ_FLAG_HIDDEN); continue; }
    lv_obj_clear_flag(doseBtn[i], LV_OBJ_FLAG_HIDDEN);
    fmtDl(a, sizeof(a), doseDl[i]);
    snprintf(tt, sizeof(tt), "%s l", a);
    lv_label_set_text((lv_obj_t *)lv_obj_get_child(doseBtn[i], 0), tt);
  }
}

static lv_obj_t *setMkBtn(lv_obj_t *p, const char *txt, const lv_font_t *f, int x, int y, int w, int h, void (*cb)(lv_event_t *), void *ud)
{
  lv_obj_t *b = lv_btn_create(p);
  lv_obj_set_pos(b, x, y);
  lv_obj_set_size(b, w, h);
  lv_obj_set_style_radius(b, 12, 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(0x2B3A4D), 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(0x4A6A90), LV_STATE_PRESSED);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_t *l = lv_label_create(b);
  lv_obj_set_style_text_font(l, f, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(0xFFFFFF), 0);
  lv_label_set_text(l, txt);
  lv_obj_center(l);
  if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
  return b;
}

static lv_obj_t *setMkPage(lv_obj_t *root)
{
  lv_obj_t *p = lv_obj_create(root);
  lv_obj_remove_style_all(p);
  lv_obj_set_size(p, 800, 408);
  lv_obj_set_pos(p, 0, 72);
  lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(p, LV_OBJ_FLAG_HIDDEN);
  return p;
}

static lv_obj_t *setMkSwitch(lv_obj_t *page, int x, int y, int id)
{
  lv_obj_t *sw = lv_switch_create(page);
  lv_obj_set_size(sw, 100, 50);
  lv_obj_set_pos(sw, x, y);
  lv_obj_add_event_cb(sw, setSwCb, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)id);
  return sw;
}

static void cmpAdjustCb(lv_event_t* e) {
  int d = (int)(intptr_t)lv_event_get_user_data(e);
  long v = (long)cmpMl + d;
  if (v < 0) v = 0;
  if (v > 16383) v = 16383;
  char cmd[24];
  snprintf(cmd, sizeof(cmd), "SETCMP=%ld\n", v);

  STM32Serial.write(cmd);
  setToastShow(cmd);
}

static void cmpAutoCb(lv_event_t* e) {
  bool on = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
  STM32Serial.write(on ? "CMPAUTO=1" : "CMPAUTO=0\n");
}

static void cmpPageBuild() {
  lv_obj_t* p = setPage[PG_CMP];
  uiMkLabel(p, &lib_bold_32, 0xFFFFFF, "Korekta wybiegu", 20, 20);

  char t[24];
  snprintf(t, sizeof(t), "%lu ml", cmpMl);
  cmpValLbl = uiMkLabel(p, &lib_bold_48, 0x9FD3FF, t, 20, 90);
  //cmpValLbl = uiMkLabel(p, &lib_bold_48, 0x9FD3FF, "0 ml", 20, 90);
  setMkBtn(p, "-100", &lib_bold_32, 20, 200, 160, 80, cmpAdjustCb, (void*)(intptr_t)-100);
  setMkBtn(p, "-10",  &lib_bold_32, 200, 200, 160, 80, cmpAdjustCb, (void*)(intptr_t)-10);
  setMkBtn(p, "+10",  &lib_bold_32, 380, 200, 160, 80, cmpAdjustCb, (void*)(intptr_t)+10);
  setMkBtn(p, "+100", &lib_bold_32, 560, 200, 160, 80, cmpAdjustCb, (void*)(intptr_t)+100);
  uiMkLabel(p, &lib_bold_32, 0xFFFFFF, "AUTO", 20, 330);
  swCmpAuto = lv_switch_create(p);
  lv_obj_set_size(swCmpAuto, 100, 50);
  lv_obj_set_pos(swCmpAuto, 680, 320);
  lv_obj_add_event_cb(swCmpAuto, cmpAutoCb, LV_EVENT_VALUE_CHANGED, NULL);
  STM32Serial.print("GET\n");
}

static void setRootBuild()
{
  static const char *const mn[9] = {"Dozy", "Przepływomierz", "Kompensacja wybiegu", "Kasuj SESJĘ",
                                    "Kasuj RAZEM", "Przełączniki", "Hasło", "Wersja", "Zegar"};
    static const char *const kt[13] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", ",", "0", "<", "OK"};
  static const int kv[13] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 12, 0, 10, 11};

  setRoot = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(setRoot);
  lv_obj_set_size(setRoot, 800, 480);
  lv_obj_set_pos(setRoot, 0, 0);
  lv_obj_set_style_bg_opa(setRoot, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(setRoot, lv_color_hex(0x101820), 0);
  lv_obj_clear_flag(setRoot, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t *bar = lv_obj_create(setRoot);
  lv_obj_remove_style_all(bar);
  lv_obj_set_size(bar, 800, 72);
  lv_obj_set_pos(bar, 0, 0);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(bar, lv_color_hex(0x1F2A36), 0);
  lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);

  setTitle = uiMkLabel(bar, &lib_bold_48, 0xFFFFFF, "USTAWIENIA", 20, 8);
  lv_obj_t *bb = setMkBtn(bar, "ZAMKNIJ", &lib_bold_32, 590, 8, 190, 56, setBackCb, NULL);
  setBackLbl = (lv_obj_t *)lv_obj_get_child(bb, 0);

  for (int i = 0; i < PG_COUNT; i++) setPage[i] = setMkPage(setRoot); cmpPageBuild();

  for (int i = 0; i < 9; i++)
    setMkBtn(setPage[PG_MENU], mn[i], &lib_bold_32, 20 + (i % 2) * 390, 8 + (i / 2) * 80, 370, 70,
             setMenuCb, (void *)(intptr_t)i);

  for (int i = 0; i < UI_MAXD; i++)
    doseBtn[i] = setMkBtn(setPage[PG_DOSE], "--", &lib_bold_48, 20 + (i % 3) * 260, 20 + (i / 3) * 170, 240, 150,
                          doseSelCb, (void *)(intptr_t)i);

  pinMsg = uiMkLabel(setPage[PG_PIN], &lib_bold_32, 0x9FD3FF, "Wpisz 4 cyfry", 0, 0);
  lv_obj_align(pinMsg, LV_ALIGN_TOP_MID, 0, 4);
  pinDots = uiMkLabel(setPage[PG_PIN], &lib_bold_48, 0xFFFFFF, "- - - - ", 0, 0);
  lv_obj_align(pinDots, LV_ALIGN_TOP_MID, 0, 46);

  for (int i = 0; i < 13; i++)
    setMkBtn(setPage[PG_PIN], kt[i], &lib_bold_48, 195 + (i % 4) * 140, 108 + (i / 4) * 72, 130, 64,
             pinKeyCb, (void *)(intptr_t)kv[i]);


  setMkBtn(setPage[PG_PASS], "Zmień PIN", &lib_bold_32, 20, 12, 370, 76, passChangeCb, NULL);
  uiMkLabel(setPage[PG_PASS], &lib_bold_32, 0xFFFFFF, "Wejście bez hasła", 20, 128);
  swNoPin = setMkSwitch(setPage[PG_PASS], 680, 120, 0);
  uiMkLabel(setPage[PG_PASS], &lib_bold_20, 0xB0BEC5, "Po wyłączeniu ustawienia wymagają PIN-u. Domyślny PIN: 1234.", 20, 190);

  uiMkLabel(setPage[PG_SW], &lib_bold_32, 0xFFFFFF, "Dotyk na kafelkach dóz", 20, 28);
  swTouch = setMkSwitch(setPage[PG_SW], 680, 20, 1);
  uiMkLabel(setPage[PG_SW], &lib_bold_32, 0xFFFFFF, "Ekranowe START / STOP", 20, 108);
  swScr = setMkSwitch(setPage[PG_SW], 680, 100, 2);
  uiMkLabel(setPage[PG_SW], &lib_bold_20, 0xB0BEC5, "Działanie tych funkcji zostanie dodane w następnym etapie.", 20, 190);

  setToast = uiMkLabel(setRoot, &lib_bold_32, 0xF2B600, "", 0, 0);
  lv_obj_align(setToast, LV_ALIGN_BOTTOM_MID, 0, -8);
  lv_obj_add_flag(setToast, LV_OBJ_FLAG_HIDDEN);
}

static void setRootOpen()
{
  if (setRoot) return;
  setRootBuild();
  setOpen = true;
  setLastAct = millis();
  if (setNoPin) setShow(PG_MENU); else pinStart(0);
}

static void gearCb(lv_event_t *e)
{
  (void)e;
  if (uiStateIdx != 0 || setRoot) return;   /* tylko w stanie GOTOWA */
  setRootOpen();
}

static void gearBuild(lv_obj_t *parent)
{
  static lv_point_t gp[8][2];
  gearBtn = lv_obj_create(parent);
  lv_obj_remove_style_all(gearBtn);
  lv_obj_set_size(gearBtn, 64, 64);
  lv_obj_set_pos(gearBtn, 730, 4);
  lv_obj_clear_flag(gearBtn, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(gearBtn, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(gearBtn, gearCb, LV_EVENT_CLICKED, NULL);

  for (int k = 0; k < 8; k++) {
    float a = k * (float)M_PI / 4.0f;
    gp[k][0].x = (lv_coord_t)(32 + 14 * cosf(a));
    gp[k][0].y = (lv_coord_t)(32 + 14 * sinf(a));
    gp[k][1].x = (lv_coord_t)(32 + 25 * cosf(a));
    gp[k][1].y = (lv_coord_t)(32 + 25 * sinf(a));
    lv_obj_t *l = lv_line_create(gearBtn);
    lv_line_set_points(l, gp[k], 2);
    lv_obj_set_style_line_width(l, 9, 0);
    lv_obj_set_style_line_color(l, lv_color_hex(0x101820), 0);
    lv_obj_clear_flag(l, LV_OBJ_FLAG_CLICKABLE);
  }
  lv_obj_t *ring = lv_obj_create(gearBtn);
  lv_obj_remove_style_all(ring);
  lv_obj_set_size(ring, 38, 38);
  lv_obj_center(ring);
  lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(ring, 9, 0);
  lv_obj_set_style_border_color(ring, lv_color_hex(0x101820), 0);
  lv_obj_clear_flag(ring, LV_OBJ_FLAG_CLICKABLE);
}

static void setTick(lv_timer_t *t)
{
  static int lastReady = -1;
  (void)t;
  scrSync();
  bool ready = (uiStateIdx == 0);
  if ((int)ready != lastReady) {
    lastReady = (int)ready;
    lv_obj_set_style_opa(gearBtn, ready ? LV_OPA_COVER : LV_OPA_30, 0);
  }
  if (!setRoot) return;
  if (setCur == PG_DOSE) dosePageRefresh();
  if (doseWait >= 0 && (uint32_t)(millis() - doseWaitT0) > 800UL) {
    if (doseWaitTry < 3) {
      STM32Serial.print("SETD=" + String(doseWait) + "," + String(doseWaitVal) + "\n");
      doseWaitTry++; doseWaitT0 = millis();
    } else { doseWait = -1; dbgHold = true;
      setToastShow((String("STM: ") + dbgLine + " B+" + String(rxdB - rxdB0) + " O" + String(rxdOre) + "\nA:" + rxA + "\nH:" + rxH).c_str()); }
  }
  if (!ready || (uint32_t)(millis() - setLastAct) > SET_IDLE_MS) { setClose(); return; }
  if (setToast && !lv_obj_has_flag(setToast, LV_OBJ_FLAG_HIDDEN) && (uint32_t)(millis() - toastT0) > (dbgHold ? 12000UL : 2500UL))
    lv_obj_add_flag(setToast, LV_OBJ_FLAG_HIDDEN);
}

/* ===== PATCH-RAPORTY: ekran raportow (dane liczy i trzyma wylacznie STM) ===== */
static lv_obj_t *repBtn = NULL, *repRoot = NULL, *repTabBtn[3] = {NULL, NULL, NULL};
static lv_obj_t *repListBox = NULL, *repLblD = NULL, *repLblV = NULL, *repSumLbl = NULL, *repClrLbl = NULL;
static char     repTab = 'D';
static String   repRowsD, repRowsV;
static uint32_t repSumMl = 0, repUndatedMl = 0, repLastAct = 0, repClrT0 = 0;
static bool     repOpen = false;

static void repFmtL(char *o, size_t n, uint32_t ml)
{
  uint32_t dl = (ml + 50U) / 100U;
  snprintf(o, n, "%lu,%lu l", (unsigned long)(dl / 10U), (unsigned long)(dl % 10U));
}

static void repTabPaint(void)
{
  const char tc[3] = {'D', 'W', 'M'};
  for (int i = 0; i < 3; i++)
    if (repTabBtn[i]) lv_obj_set_style_bg_color(repTabBtn[i], lv_color_hex(tc[i] == repTab ? 0x2B5A8C : 0x2B3A4D), 0);
}

static void repShow(const char *a, const char *b)
{
  lv_label_set_text(repLblD, a);
  lv_label_set_text(repLblV, b);
  lv_obj_scroll_to_y(repListBox, 0, LV_ANIM_OFF);
}

static void repRequest(void)
{
  repRowsD = ""; repRowsV = ""; repSumMl = 0; repUndatedMl = 0;
  repShow("Wczytywanie...", "");
  lv_label_set_text(repSumLbl, "");
  STM32Serial.print(String("REP=") + String(repTab) + "\n");
}

static void repHide(void)
{
  if (repRoot) lv_obj_add_flag(repRoot, LV_OBJ_FLAG_HIDDEN);
  repOpen = false;
}

static void repCloseCb(lv_event_t *e) { (void)e; repHide(); }

static void repOpenCb(lv_event_t *e)
{
  (void)e;
  if (uiStateIdx != 0 || !repRoot) return;
  lv_obj_move_foreground(repRoot);
  lv_obj_clear_flag(repRoot, LV_OBJ_FLAG_HIDDEN);
  repOpen = true;
  repLastAct = millis();
  repTabPaint();
  repRequest();
}

static void repTabCb(lv_event_t *e)
{
  repTab = (char)(intptr_t)lv_event_get_user_data(e);
  repLastAct = millis();
  repTabPaint();
  repRequest();
}

static void repClrCb(lv_event_t *e)
{
  (void)e;
  repLastAct = millis();
  if (repClrT0 != 0 && (uint32_t)(millis() - repClrT0) < 4000UL) {
    STM32Serial.print("RREP\n");
    repClrT0 = 0;
    lv_label_set_text(repClrLbl, "KASUJ");
  } else {
    repClrT0 = millis();
    lv_label_set_text(repClrLbl, "NA PEWNO?");
  }
}

static void repTick(lv_timer_t *t)
{
  (void)t;
  if (!repRoot) return;
  if (repClrT0 != 0 && (uint32_t)(millis() - repClrT0) >= 4000UL) {
    repClrT0 = 0;
    lv_label_set_text(repClrLbl, "KASUJ");
  }
  if (repOpen && (uiStateIdx != 0 || (uint32_t)(millis() - repLastAct) > 60000UL)) repHide();
}

/* wywolywane pod lvgl_port_lock; zwraca true gdy linia byla raportowa */
static bool repHandleLine(const char *s)
{
  if (strncmp(s, "RP", 2) != 0) return false;
  if (!repRoot || !repOpen) return true;
  if (!strncmp(s, "RPN", 3)) {
    repShow("BRAK DATY", "");
    lv_label_set_text(repSumLbl, "Ustaw zegar w STM");
  } else if (!strncmp(s, "RPC", 3)) {
    repRequest();
  } else if (!strncmp(s, "RPH=", 4)) {
    const char *c = strchr(s + 4, ',');
    repRowsD = ""; repRowsV = ""; repSumMl = 0;
    repUndatedMl = c ? strtoul(c + 1, NULL, 10) : 0;
  } else if (!strncmp(s, "RPL=", 4)) {
    String r(s + 4);
    int c1 = r.indexOf(','), c2 = r.indexOf(',', c1 + 1);
    if (c1 < 0 || c2 < 0) return true;
    String d = r.substring(c1 + 1, c2), o;
    uint32_t ml = strtoul(r.c_str() + c2 + 1, NULL, 10);
    char v[24];
    if (d.length() == 10)     o = d.substring(8, 10) + "." + d.substring(5, 7) + "." + d.substring(0, 4);
    else if (d.length() == 7) o = d.substring(5, 7) + "." + d.substring(0, 4);
    else                      o = d;
    if (r[0] == 'W') o = "od " + o;
    repFmtL(v, sizeof(v), ml);
    repRowsD += o + "\n";
    repRowsV += String(v) + "\n";
    repSumMl += ml;
  } else if (!strncmp(s, "RPE=", 4)) {
    char v[24], t[64];
    const char *lab = (s[4] == 'W') ? "Suma 12 tyg.: " : (s[4] == 'M') ? "Suma 12 mies.: " : "Suma 31 dni: ";
    if (repRowsD.length() == 0) { repShow("Brak danych", ""); lv_label_set_text(repSumLbl, ""); return true; }
    repShow(repRowsD.c_str(), repRowsV.c_str());
    repFmtL(v, sizeof(v), repSumMl);
    snprintf(t, sizeof(t), "%s%s", lab, v);
    lv_label_set_text(repSumLbl, t);
  }
  return true;
}

static void repBuild(lv_obj_t *parent)
{
  const char *tn[3] = {"DZIEN", "TYDZIEN", "MIESIAC"};
  const char tc[3]  = {'D', 'W', 'M'};
  repBtn = setMkBtn(parent, "RAP", &lib_bold_32, 644, 4, 78, 64, repOpenCb, NULL);

  repRoot = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(repRoot);
  lv_obj_set_size(repRoot, 800, 480);
  lv_obj_set_pos(repRoot, 0, 0);
  lv_obj_set_style_bg_opa(repRoot, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(repRoot, lv_color_hex(0x101820), 0);
  lv_obj_clear_flag(repRoot, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t *bar = lv_obj_create(repRoot);
  lv_obj_remove_style_all(bar);
  lv_obj_set_size(bar, 800, 72);
  lv_obj_set_pos(bar, 0, 0);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(bar, lv_color_hex(0x1F2A36), 0);
  lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
  uiMkLabel(bar, &lib_bold_48, 0xFFFFFF, "RAPORTY", 20, 8);
  setMkBtn(bar, "ZAMKNIJ", &lib_bold_32, 590, 8, 190, 56, repCloseCb, NULL);

  for (int i = 0; i < 3; i++)
    repTabBtn[i] = setMkBtn(repRoot, tn[i], &lib_bold_32, 20 + i * 260, 84, 240, 56, repTabCb, (void *)(intptr_t)tc[i]);

  repListBox = lv_obj_create(repRoot);
  lv_obj_remove_style_all(repListBox);
  lv_obj_set_size(repListBox, 760, 250);
  lv_obj_set_pos(repListBox, 20, 150);
  repLblD = uiMkLabel(repListBox, &lib_bold_32, 0xFFFFFF, "", 0, 0);
  repLblV = uiMkLabel(repListBox, &lib_bold_32, 0x9FD3FF, "", 380, 0);
  lv_obj_set_width(repLblV, 380);
  lv_obj_set_style_text_align(repLblV, LV_TEXT_ALIGN_RIGHT, 0);

  repSumLbl = uiMkLabel(repRoot, &lib_bold_32, 0xF2B600, "", 20, 420);
  lv_obj_t *cb = setMkBtn(repRoot, "KASUJ", &lib_bold_32, 590, 412, 190, 56, repClrCb, NULL);
  repClrLbl = lv_obj_get_child(cb, 0);

  lv_obj_add_flag(repRoot, LV_OBJ_FLAG_HIDDEN);
  lv_timer_create(repTick, 500, NULL);
}

static void setBuild(lv_obj_t *parent)
{
  setLoad();
  gearBuild(parent);
  repBuild(parent);   /* PATCH-RAPORTY */
  lv_timer_create(setTick, 200, NULL);
}
/* ===== PATCH-ETAP5B ===== */
/* ===== KONIEC PATCH-ETAP5A ===== */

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

    setBuild(lv_layer_top());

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
                if (!repHandleLine(response.c_str())) uiHandleLine(response.c_str());   /* PATCH-RAPORTY */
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
