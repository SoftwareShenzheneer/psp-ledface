set(sources
    "main.c"
    "services/apa102/apa102.c"
    "services/ledfx/ledfx.c"
    "services/gatt/gatt.c"
)

set(include_dirs
    "."
    "services/apa102"
    "services/ledfx"
    "services/gatt"
)

set(requires
    bt
    nvs_flash
    esp_driver_spi
    esp_driver_gpio
    heap
)

idf_component_register(
    SRCS ${sources}
    INCLUDE_DIRS ${include_dirs}
    REQUIRES ${requires}
)
