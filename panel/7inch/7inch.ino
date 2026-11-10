#include <Arduino.h>
#include <Waveshare_ST7262_LVGL.h>
#include <lvgl.h>
#include <demos/lv_demos.h>

HardwareSerial STM32Serial(1);
lv_obj_t *lblStm;
lv_obj_t *lblEnc;

void readStm32Response();

static void cmdBtnCb(lv_event_t *e)
{
    char cmd = (char)(intptr_t)lv_event_get_user_data(e);
    STM32Serial.write(cmd);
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

    lv_demo_widgets();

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
    lv_obj_set_style_text_color(lblStm, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_color(lblStm, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(lblStm, LV_OPA_COVER, 0);
    lv_obj_align(lblStm, LV_ALIGN_TOP_MID, 0, 5);

    lvgl_port_unlock();

    STM32Serial.begin(115200, SERIAL_8N1, 44, 43);
}

void loop()
{
    static uint32_t lastPing = 0;

    if (millis() - lastPing > 2000)
    {
        lastPing = millis();
        STM32Serial.print("p");
    }

    readStm32Response();
    delay(10);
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
                if (response.startsWith("ENC="))
                    lv_label_set_text_fmt(lblEnc, "Enkoder: %s", response.c_str() + 4);
                else
                    lv_label_set_text_fmt(lblStm, "STM32: %s", response.c_str());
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