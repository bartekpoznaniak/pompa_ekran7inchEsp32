 #include <math.h>
 #include <Arduino.h>
 #include <Waveshare_ST7262_LVGL.h>
 #include <lvgl.h>
 //#include <demos/lv_demos.h>
// VERSIOION BP41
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
#define RT_X0 277 // 520   // lewy górny róg piktogramu na ekranie
#define RT_Y0 103 // 80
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
static void styleGlassBtn(lv_obj_t *b)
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

    lv_obj_t *btnP = lv_btn_create(lv_layer_top());
    styleGlassBtn(btnP); // PATCH-UI
    
    // lv_obj_set_size(btnP, 150, 60);
    // lv_obj_set_pos(btnP, RT_X0 + 20, RT_Y0 + 250)

    lv_obj_set_size(btnP, 128, 51);
    lv_obj_set_pos(btnP, 336, 316);    

    lv_obj_t *lp = lv_label_create(btnP);
    lv_label_set_text(lp, "POMPA");
    lv_obj_center(lp);
    lv_obj_add_event_cb(btnP, [](lv_event_t *e) {
    STM32Serial.write(pumpOn ? 'x' : 's');
    }, LV_EVENT_CLICKED, NULL);

    lblStm = lv_label_create(lv_layer_top());

    lblEnc = lv_label_create(lv_layer_top());
    lv_label_set_text(lblEnc, "Enkoder: ---");
    lv_obj_set_style_text_color(lblEnc, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_color(lblEnc, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(lblEnc, LV_OPA_COVER, 0);
    lv_obj_align(lblEnc, LV_ALIGN_TOP_MID, 0, 40);

    const char *names[3] = {"-", "ZERO", "+"};
    const char cmds[3]   = {'d', 'z', 'u'};
    for (int i = 0; i < 3; i++)
    {
        lv_obj_t *b = lv_btn_create(lv_layer_top());
        lv_obj_set_size(b, 120, 60);
        lv_obj_align(b, LV_ALIGN_BOTTOM_MID, (i - 1) * 140, -20);
        lv_obj_add_event_cb(b, cmdBtnCb, LV_EVENT_CLICKED, (void *)(intptr_t)cmds[i]);
        lv_obj_t *t = lv_label_create(b);
        lv_label_set_text(t, names[i]);
        lv_obj_center(t);
    }

    lv_label_set_text(lblStm, "STM32: czekam...");

// PATCH-TEST UI
lblPls = lv_label_create(lv_layer_top());
lv_label_set_text(lblPls, "Impulsy: ---");
lv_obj_set_style_text_color(lblPls, lv_color_hex(0xFFFFFF), 0);
lv_obj_set_style_bg_color(lblPls, lv_color_hex(0x000000), 0);
lv_obj_set_style_bg_opa(lblPls, LV_OPA_COVER, 0);
lv_obj_align(lblPls, LV_ALIGN_TOP_MID, 0, 70);
lblBtn = lv_label_create(lv_layer_top());
lv_label_set_text(lblBtn, "Przyciski(maska): ---");
lv_obj_set_style_text_color(lblBtn, lv_color_hex(0xFFFFFF), 0);
lv_obj_set_style_bg_color(lblBtn, lv_color_hex(0x000000), 0);
lv_obj_set_style_bg_opa(lblBtn, LV_OPA_COVER, 0);
lv_obj_align(lblBtn, LV_ALIGN_TOP_LEFT, 10, 5);
lv_obj_t *bz = lv_btn_create(lv_layer_top());
lv_obj_set_size(bz, 120, 50);
lv_obj_align(bz, LV_ALIGN_TOP_RIGHT, -10, 5);
lv_obj_add_event_cb(bz, [](lv_event_t *e) { STM32Serial.write('c'); }, LV_EVENT_CLICKED, NULL);
lv_obj_t *bzl = lv_label_create(bz);
lv_label_set_text(bzl, "ZERUJ IMP");
lv_obj_center(bzl);
    lv_obj_set_style_text_color(lblStm, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_color(lblStm, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(lblStm, LV_OPA_COVER, 0);
    lv_obj_align(lblStm, LV_ALIGN_TOP_MID, 0, 5);

    // PATCH-LOG: podglad stanu i dziennika z STM (lewa kolumna)
    lblLive = lv_label_create(lv_layer_top());
    lv_label_set_text(lblLive, "STAN: ?");
    lv_obj_set_style_text_color(lblLive, lv_color_hex(0xFFFF00), 0);
    lv_obj_set_style_bg_color(lblLive, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(lblLive, LV_OPA_COVER, 0);
    lv_obj_set_width(lblLive, 262);
    lv_obj_set_pos(lblLive, 5, 32);

    lblLog = lv_label_create(lv_layer_top());
    lv_label_set_text(lblLog, "");
    lv_label_set_long_mode(lblLog, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_color(lblLog, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_color(lblLog, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(lblLog, LV_OPA_COVER, 0);
    lv_obj_set_size(lblLog, 262, 215);
    lv_obj_set_pos(lblLog, 5, 100);

    lvgl_port_unlock();

    STM32Serial.begin(115200, SERIAL_8N1, 44, 43);
}

void loop()
{
    static uint32_t lastPing = 0;

    if (millis() - lastPing > 2000)
    {
        lastPing = millis();
        //STM32Serial.print("p");
        STM32Serial.write('q');
    }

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
                lvgl_port_lock(-1);
                uiTap(response);   // PATCH-LOG

                if (response.startsWith("ENC="))
                lv_label_set_text_fmt(lblEnc, "Enkoder: %s", response.c_str() + 4);
                else {
                if (response.startsWith("PLS=")) // PATCH-TEST
lv_label_set_text_fmt(lblPls, "Impulsy: %s", response.c_str() + 4);
else if (response.startsWith("BM="))
lv_label_set_text_fmt(lblBtn, "Przyciski(maska): %s", response.c_str() + 3);
else if (response.startsWith("RUN=") || response.startsWith("FLOW=")) // PATCH-DOZOWNIK
pumpOn = true;
else if (response.startsWith("DONE=") || response.startsWith("ERR="))
pumpOn = false;
else if (response.startsWith("PUMP="))
                    pumpOn = (response[5] == '1');
                lv_label_set_text_fmt(lblStm, "STM32: %s", response.c_str());
}
                // if (response.startsWith("ENC="))
                //     lv_label_set_text_fmt(lblEnc, "Enkoder: %s", response.c_str() + 4);
                // else
                //     lv_label_set_text_fmt(lblStm, "STM32: %s", response.c_str());
                lvgl_port_unlock();
            }

            // {
            //     lvgl_port_lock(-1);
            //     lv_label_set_text_fmt(lblStm, "STM32: %s", response.c_str());
            //     lvgl_port_unlock();
            // }

            response = "";
        }
        else if (c != '\r')
        {
            response += c;
        }
    }
}