cmake_minimum_required(VERSION 3.16)

# TraceBay-MCU: STM32F103C8T6
project(stm32f103c8t6_demo C ASM)

set(MCU_FLAGS
    -mcpu=cortex-m3
    -mthumb
    -ffunction-sections
    -fdata-sections
    -Wall
    -g
    -O0
)

add_definitions(-DUSE_HAL_DRIVER -DSTM32F103xB)

# 链接脚本
set(LINKER_SCRIPT ${CMAKE_SOURCE_DIR}/Start/STM32F103XX_FLASH.ld)

# 包含路径
include_directories(
    Drivers/CMSIS/Core/Include
    Drivers/CMSIS/Device/ST/STM32F1xx/Include
    Drivers/STM32F1xx_HAL_Driver/Inc
    User/Inc
    Drivers/LED
)

# 源文件
file(GLOB_RECURSE USER_SOURCES
    User/Src/*.c
    Drivers/LED/led.c
)
file(GLOB_RECURSE HAL_SOURCES
    Drivers/STM32F1xx_HAL_Driver/Src/*.c
)

list(FILTER HAL_SOURCES EXCLUDE REGEX "stm32f1xx_hal_timebase_.*_template.c$")

# 启动文件
set(STARTUP ${CMAKE_SOURCE_DIR}/Start/startup_stm32f103xb.s)

set(TARGET_ELF ${PROJECT_NAME}.elf)

# 生成 ELF 可执行文件
add_executable(${TARGET_ELF} ${USER_SOURCES} ${HAL_SOURCES} ${STARTUP})

# 编译和链接选项
target_compile_options(${TARGET_ELF} PRIVATE ${MCU_FLAGS})
target_link_options(${TARGET_ELF} PRIVATE
    ${MCU_FLAGS}
    -T${LINKER_SCRIPT}
    -Wl,--gc-sections
    -Wl,--print-memory-usage
    -Wl,-Map=${PROJECT_NAME}.map
)

# 指定 C 标准
set_property(TARGET ${TARGET_ELF} PROPERTY C_STANDARD 11)
set_property(TARGET ${TARGET_ELF} PROPERTY CXX_STANDARD 17)

# 构建后生成 BIN 文件并输出体积信息
add_custom_command(TARGET ${TARGET_ELF} POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary ${TARGET_ELF} ${PROJECT_NAME}.bin
    COMMAND ${CMAKE_SIZE} ${TARGET_ELF}
    COMMENT "Build complete: BIN and size generated."
)
