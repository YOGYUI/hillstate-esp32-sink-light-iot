idf_component_register(
    SRCS "main.cpp"
         "src/module_gpio.cpp"
         "src/module_mqtt.cpp"
         "src/module_timer.cpp"
         "src/module_wifi_provisioning.cpp"
         "src/module_httpserver.cpp"
    INCLUDE_DIRS "." "include"
)

spiffs_create_partition_image(spiffs ../web FLASH_IN_PROJECT)
