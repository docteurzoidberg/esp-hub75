# SPDX-FileCopyrightText: 2026 Stuart Parmenter
# SPDX-License-Identifier: MIT

# The RMT driver has its own component since ESP-IDF 5.3
if(IDF_VERSION_MAJOR GREATER 5 OR (IDF_VERSION_MAJOR EQUAL 5 AND IDF_VERSION_MINOR GREATER_EQUAL 3))
    set(RMT_COMPONENT esp_driver_rmt)
else()
    set(RMT_COMPONENT driver)
endif()

idf_component_register(
    SRCS "main.cpp"
    INCLUDE_DIRS "." "../../../common"
    REQUIRES hub75 esp_timer ${RMT_COMPONENT}
)
