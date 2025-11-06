#include <stdio.h>
#include "lora.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "driver/adc.h"
#include "esp_mac.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "driver/spi_common.h"  

#include "mqtt_client.h"

// --- CONFIGURAÇÕES ---
#define WIFI_SSID        "Fernando"
#define MAX_TENTATIVAS_LORA 5
#define WIFI_PASS        "fernando123"
#define THINGSBOARD_HOST "thingsboard.cloud"
#define ACCESS_TOKEN     "7rnE0hAfHAtxOMZ0A69G"

#define WIFI_CONNECTED_BIT BIT0

static const char *TAG = "GATEWAY";
static const char *TAG_LORA = "LORA";

static esp_mqtt_client_handle_t client = NULL;
static EventGroupHandle_t wifi_event_group;

// ==========================================================
// WIFI & MQTT (Mantidos iguais, apenas compactados para leitura)
// ==========================================================
static void wifi_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data) {
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGW(TAG, "Wi-Fi desconectado, tentando reconectar...");
        vTaskDelay(pdMS_TO_TICKS(2000));
        esp_wifi_connect();
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ESP_LOGI(TAG, "Wi-Fi conectado!");
        xEventGroupSetBits(wifi_event_group, WIFI_CONNECTED_BIT);
    }
}

static void wifi_init(void) {
    esp_netif_init();
    esp_event_loop_create_default();
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    esp_wifi_init(&cfg);
    wifi_config_t wifi_config = { .sta = { .ssid = WIFI_SSID, .password = WIFI_PASS, }, };
    wifi_event_group = xEventGroupCreate();
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL);
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &wifi_config);
    esp_wifi_start();
    xEventGroupWaitBits(wifi_event_group, WIFI_CONNECTED_BIT, pdFALSE, pdFALSE, portMAX_DELAY);
}

static void mqtt_event_handler(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data) {
    if (event_id == MQTT_EVENT_CONNECTED) ESP_LOGI("MQTT", "Conectado ao ThingsBoard!");
    else if (event_id == MQTT_EVENT_DISCONNECTED) ESP_LOGW("MQTT", "Desconectado do ThingsBoard!");
}

static void mqtt_init(void) {
    char uri[128];
    snprintf(uri, sizeof(uri), "mqtt://%s:1883", THINGSBOARD_HOST);
    esp_mqtt_client_config_t mqtt_cfg = { .broker.address.uri = uri, .credentials.username = ACCESS_TOKEN, };
    client = esp_mqtt_client_init(&mqtt_cfg);
    esp_mqtt_client_register_event(client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);
    esp_mqtt_client_start(client);
}

// ==========================================================
// LORA - FUNÇÕES CRÍTICAS
// ==========================================================

// Função para enviar ACK de volta ao sensor
static void send_ack(uint32_t id)
{
    char ack_msg[32];
    snprintf(ack_msg, sizeof(ack_msg), "ACK:%lu", (unsigned long)id);
    
    // 1. Coloca em modo de espera (opcional, depende da lib, mas seguro)
    lora_idle();
    
    // 2. Envia o pacote (esta função geralmente bloqueia até terminar o envio)
    lora_send_packet((uint8_t*)ack_msg, strlen(ack_msg));
    ESP_LOGI(TAG_LORA, "ACK enviado para ID: %lu", (unsigned long)id);
    
    // 3. IMPORTANTE: Voltar imediatamente para modo de recepção
    lora_receive();
}

void process_lora_packet(const char *packet, int packet_len)
{
    uint32_t id = 0;
    float temp = 0.0f, tds = 0.0f;

    // Garante que a string tem terminador nulo para o sscanf
    char safe_packet[128];
    if (packet_len >= sizeof(safe_packet)) packet_len = sizeof(safe_packet) - 1;
    memcpy(safe_packet, packet, packet_len);
    safe_packet[packet_len] = '\0';

    if (sscanf(safe_packet, "ID:%lu;TEMP:%f;TDS:%f", &id, &temp, &tds) == 3) {
        ESP_LOGI(TAG_LORA, "[RX] ID:%lu | Temp:%.2f | TDS:%.2f", id, temp, tds);

        // 1. Envia para nuvem PRIMEIRO (não bloqueante se QoS for 0 ou 1 sem espera)
        if (client) {
            char payload[128];
            snprintf(payload, sizeof(payload), "{\"ID\":%lu,\"Temperature\":%.2f,\"TDS\":%.2f}", id, temp, tds);
            esp_mqtt_client_publish(client, "v1/devices/me/telemetry", payload, 0, 1, 0);
            ESP_LOGI("MQTT", "Enviado nuvem: %s", payload);
        }

        // 2. Envia ACK de volta para o sensor
        // Pequeno delay para garantir que o sensor do outro lado mudou para modo RX
        vTaskDelay(pdMS_TO_TICKS(50)); 
        send_ack(id);

    } else {
        ESP_LOGW(TAG_LORA, "Pacote recebido com formato invalido: %s", safe_packet);
    }
}

void app_main(void)
{
    // Inicializa NVS e Wi-Fi antes
    nvs_flash_init();
    wifi_init();
    mqtt_init();

    // --- INICIALIZAÇÃO LORA ---
    // Tenta inicializar. Se falhar aqui, verifique a fiação SPI!
// --- INICIALIZAÇÃO LORA ---
// Tenta inicializar. Se falhar aqui, verifique a fiação SPI!
    ESP_LOGI(TAG_LORA, "Inicializando LoRa...");

    if (!lora_init()) {
            ESP_LOGE(TAG_LORA, "LoRa não respondeu. Verifique conexões SPI (MISO/MOSI/SCK/CS/RST).");
            for (;;) vTaskDelay(pdMS_TO_TICKS(10000)); // trava o sistema se falhar
        }

    ESP_LOGI(TAG_LORA, "LoRa inicializado com sucesso!");
    lora_set_frequency(915e6);      // 915MHz (comum no Brasil)
    lora_enable_crc();
    lora_set_coding_rate(1);        // CR 4/5
    lora_set_bandwidth(7);          // 125 kHz
    lora_set_spreading_factor(7);   // SF7 (mude para 9 ou 10 se precisar de mais alcance, mas fica mais lento)
    lora_set_sync_word(0x12);       // Palavra de sincronia (deve ser igual no receptor e transmissor)

    ESP_LOGI(TAG_LORA, "Gateway iniciado. Aguardando pacotes na frequencia 915MHz...");

    // Entra em modo de recepção contínua
    lora_receive();

    while (1) {
        // Verifica se chegou pacote
        if (lora_received()) {
            uint8_t buf[128];
            int len = lora_receive_packet(buf, sizeof(buf));
            if (len > 0) {
                process_lora_packet((const char*)buf, len);
            }
            // Após processar, garante que volta a ouvir
             lora_receive();
        }
        // Delay curto para não travar a CPU, mas rápido o suficiente para não perder pacotes
        vTaskDelay(pdMS_TO_TICKS(10)); 
    }
}