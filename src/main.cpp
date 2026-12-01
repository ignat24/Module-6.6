
#include <Arduino.h>
#include <esp_sleep.h>
#include <driver/rtc_io.h>

class CONFIG {
public:
    static constexpr uint8_t LED_RED = 5;
    static constexpr uint8_t LED_WHITE = 6;
    static constexpr uint8_t TAMPER_PIN = 7;
    static constexpr uint8_t ADC_PIN = 8;

    static constexpr uint64_t ROUTINE_SLEEP_US =
        10ULL * 1000000;

    static constexpr uint64_t ACTIVE_SLEEP_US =
        4ULL * 1000000;

    static constexpr uint32_t MAX_SAMPLES = 1000;
    static constexpr uint32_t STACK_SIZE = 4096;
};

class LED {
private:
    uint8_t pin;

public:
    constexpr explicit LED(uint8_t ledPin)
        : pin(ledPin) {}

    void init() {
        pinMode(pin, OUTPUT);
        off();
    }

    void on() {
        digitalWrite(pin, HIGH);
    }

    void off() {
        digitalWrite(pin, LOW);
    }
};

static LED red(CONFIG::LED_RED);
static LED white(CONFIG::LED_WHITE);

RTC_DATA_ATTR uint32_t routineCounter = 0;
RTC_DATA_ATTR uint32_t sampleCount = 0;

RTC_DATA_ATTR uint16_t adcHistory[
    CONFIG::MAX_SAMPLES
] = {};

void enterDeepSleep() {

    red.off();
    white.off();

    while (digitalRead(CONFIG::TAMPER_PIN) == LOW) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }

    esp_sleep_disable_wakeup_source(
        ESP_SLEEP_WAKEUP_ALL
    );

    esp_sleep_enable_timer_wakeup(
        CONFIG::ROUTINE_SLEEP_US
    );

    esp_sleep_enable_ext0_wakeup(
        GPIO_NUM_7,
        0
    );

    rtc_gpio_pullup_en(GPIO_NUM_7);
    rtc_gpio_pulldown_dis(GPIO_NUM_7);

    Serial.println("[SYSTEM] Entering Deep Sleep...");
    Serial.flush();

    esp_deep_sleep_start();
}

void routineCheck() {

    white.on();

    uint16_t adcValue =
        analogRead(CONFIG::ADC_PIN);

    routineCounter++;

    if (sampleCount < CONFIG::MAX_SAMPLES) {

        adcHistory[sampleCount] = adcValue;
        sampleCount++;

    } else {
        Serial.println("[WARNING] RTC buffer is full");
    }

    Serial.printf(
        "[ROUTINE] Check: %lu | ADC: %u\n",
        (unsigned long)routineCounter,
        (unsigned int)adcValue
    );

    white.off();
}

void transmissionTask(void* parameter) {

    uint32_t checksToSend = routineCounter;
    uint32_t samplesToSend = sampleCount;

    routineCounter = 0;

    white.on();

    Serial.println("[ACTIVE] Establishing connection...");
    Serial.println("[ACTIVE] Entering Light Sleep...");
    Serial.flush();

    esp_sleep_disable_wakeup_source(
        ESP_SLEEP_WAKEUP_ALL
    );

    esp_sleep_enable_timer_wakeup(
        CONFIG::ACTIVE_SLEEP_US
    );

    esp_err_t result = esp_light_sleep_start();

    if (result != ESP_OK) {

        Serial.printf(
            "[ERROR] Light Sleep failed: %s\n",
            esp_err_to_name(result)
        );

        routineCounter = checksToSend;

        enterDeepSleep();
    }

    Serial.println("[ACTIVE] Light Sleep finished!");

    Serial.println("[ACTIVE] Sending data...");

    Serial.printf(
        "Routine checks: %lu\n",
        (unsigned long)checksToSend
    );

    Serial.printf(
        "ADC samples: %lu\n",
        (unsigned long)samplesToSend
    );

    for (uint32_t i = 0; i < samplesToSend; i++) {

        Serial.printf(
            "Sample %lu: %u\n",
            (unsigned long)(i + 1),
            (unsigned int)adcHistory[i]
        );
    }

    Serial.println("[ACTIVE] Data successfully sent!");

    sampleCount = 0;

    red.off();
    white.off();

    enterDeepSleep();
}

void tamperEvent() {

    red.on();

    Serial.println("[TAMPER] Trigger detected!");

    Serial.printf(
        "[TAMPER] Routine checks before event: %lu\n",
        (unsigned long)routineCounter
    );

    BaseType_t result = xTaskCreatePinnedToCore(
        transmissionTask,
        "Transmission",
        CONFIG::STACK_SIZE,
        nullptr,
        2,
        nullptr,
        1
    );

    if (result != pdPASS) {

        Serial.println(
            "[ERROR] Transmission task creation failed"
        );

        enterDeepSleep();
    }
}


void setup() {

    Serial.begin(115200);

    rtc_gpio_deinit(GPIO_NUM_7);

    pinMode(CONFIG::TAMPER_PIN, INPUT_PULLUP);
    pinMode(CONFIG::ADC_PIN, INPUT);

    analogReadResolution(12);

    red.init();
    white.init();

    esp_sleep_wakeup_cause_t wakeupReason =
        esp_sleep_get_wakeup_cause();

    switch (wakeupReason) {

        case ESP_SLEEP_WAKEUP_TIMER:

            routineCheck();
            enterDeepSleep();

            break;

        case ESP_SLEEP_WAKEUP_EXT0:

            tamperEvent();

            break;

        default:

            Serial.println("[SYSTEM] Initial startup");
            enterDeepSleep();

            break;
    }
}


void loop() {
    vTaskDelay(portMAX_DELAY);
}
