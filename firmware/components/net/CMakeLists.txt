idf_component_register(
    SRCS "wifi.cpp" "http.cpp" "adsb_client.cpp" "clock.cpp"
    INCLUDE_DIRS "include"
    REQUIRES core storage
    PRIV_REQUIRES esp_wifi esp_netif esp_event esp_http_client esp-tls mbedtls lwip esp_timer)
