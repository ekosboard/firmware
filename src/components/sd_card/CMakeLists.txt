idf_component_register(
    SRCS 
    "sd_card.c"
    "sd_card_utils.c"

    INCLUDE_DIRS
    "include"

    REQUIRES
    spi_manager
    fatfs
    sdmmc
)
