idf_component_register(
    SRCS "main.c" "fleet_store.c" "mqtt_bridge.c" "gatt_fleet.c"
    INCLUDE_DIRS "."
    REQUIRES nvs_flash bt esp_wifi esp_event esp_netif esp_coex esp_timer esp_driver_gpio
)
