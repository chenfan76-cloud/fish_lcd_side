set(src_dirs
            SPI
            LCD
            FISH_ANIM
            WIFISTA
            MYNTC)

set(include_dirs
            SPI
            LCD
            FISH_ANIM
            WIFISTA
            MYNTC)

set(requires
            driver
            esp_wifi
            esp_netif
            esp_event
            lwip)

idf_component_register(SRC_DIRS ${src_dirs}
                       INCLUDE_DIRS ${include_dirs}
                       REQUIRES ${requires})

component_compile_options(-ffast-math -O3)
