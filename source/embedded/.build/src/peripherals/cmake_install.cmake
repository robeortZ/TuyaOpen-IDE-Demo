# Install script for directory: /Users/wuchang/TuyaOpenIDE/TuyaOpenSDK/src/peripherals

# Set the install prefix
if(NOT DEFINED CMAKE_INSTALL_PREFIX)
  set(CMAKE_INSTALL_PREFIX "/usr/local")
endif()
string(REGEX REPLACE "/$" "" CMAKE_INSTALL_PREFIX "${CMAKE_INSTALL_PREFIX}")

# Set the install configuration name.
if(NOT DEFINED CMAKE_INSTALL_CONFIG_NAME)
  if(BUILD_TYPE)
    string(REGEX REPLACE "^[^A-Za-z0-9_]+" ""
           CMAKE_INSTALL_CONFIG_NAME "${BUILD_TYPE}")
  else()
    set(CMAKE_INSTALL_CONFIG_NAME "")
  endif()
  message(STATUS "Install configuration: \"${CMAKE_INSTALL_CONFIG_NAME}\"")
endif()

# Set the component getting installed.
if(NOT CMAKE_INSTALL_COMPONENT)
  if(COMPONENT)
    message(STATUS "Install component: \"${COMPONENT}\"")
    set(CMAKE_INSTALL_COMPONENT "${COMPONENT}")
  else()
    set(CMAKE_INSTALL_COMPONENT)
  endif()
endif()

# Is this installation the result of a crosscompile?
if(NOT DEFINED CMAKE_CROSSCOMPILING)
  set(CMAKE_CROSSCOMPILING "FALSE")
endif()

# Set path to fallback-tool for dependency-resolution.
if(NOT DEFINED CMAKE_OBJDUMP)
  set(CMAKE_OBJDUMP "/Users/wuchang/TuyaOpenIDE/TuyaOpenSDK/platform/tools/arm-gnu-toolchain-13.3.rel1-darwin-x86_64-arm-none-eabi/bin/arm-none-eabi-objdump")
endif()

if(NOT CMAKE_INSTALL_LOCAL_ONLY)
  # Include the install script for the subdirectory.
  include("/Users/wuchang/TuyaOpenIDE/projects/tuya-t5-pixel-tuya-t5-pixel-chat-picture/source/embedded/.build/src/peripherals/audio_codecs/cmake_install.cmake")
endif()

if(NOT CMAKE_INSTALL_LOCAL_ONLY)
  # Include the install script for the subdirectory.
  include("/Users/wuchang/TuyaOpenIDE/projects/tuya-t5-pixel-tuya-t5-pixel-chat-picture/source/embedded/.build/src/peripherals/display/cmake_install.cmake")
endif()

if(NOT CMAKE_INSTALL_LOCAL_ONLY)
  # Include the install script for the subdirectory.
  include("/Users/wuchang/TuyaOpenIDE/projects/tuya-t5-pixel-tuya-t5-pixel-chat-picture/source/embedded/.build/src/peripherals/tp/cmake_install.cmake")
endif()

if(NOT CMAKE_INSTALL_LOCAL_ONLY)
  # Include the install script for the subdirectory.
  include("/Users/wuchang/TuyaOpenIDE/projects/tuya-t5-pixel-tuya-t5-pixel-chat-picture/source/embedded/.build/src/peripherals/encoder/cmake_install.cmake")
endif()

if(NOT CMAKE_INSTALL_LOCAL_ONLY)
  # Include the install script for the subdirectory.
  include("/Users/wuchang/TuyaOpenIDE/projects/tuya-t5-pixel-tuya-t5-pixel-chat-picture/source/embedded/.build/src/peripherals/button/cmake_install.cmake")
endif()

if(NOT CMAKE_INSTALL_LOCAL_ONLY)
  # Include the install script for the subdirectory.
  include("/Users/wuchang/TuyaOpenIDE/projects/tuya-t5-pixel-tuya-t5-pixel-chat-picture/source/embedded/.build/src/peripherals/led/cmake_install.cmake")
endif()

if(NOT CMAKE_INSTALL_LOCAL_ONLY)
  # Include the install script for the subdirectory.
  include("/Users/wuchang/TuyaOpenIDE/projects/tuya-t5-pixel-tuya-t5-pixel-chat-picture/source/embedded/.build/src/peripherals/joystick/cmake_install.cmake")
endif()

if(NOT CMAKE_INSTALL_LOCAL_ONLY)
  # Include the install script for the subdirectory.
  include("/Users/wuchang/TuyaOpenIDE/projects/tuya-t5-pixel-tuya-t5-pixel-chat-picture/source/embedded/.build/src/peripherals/pmic/cmake_install.cmake")
endif()

if(NOT CMAKE_INSTALL_LOCAL_ONLY)
  # Include the install script for the subdirectory.
  include("/Users/wuchang/TuyaOpenIDE/projects/tuya-t5-pixel-tuya-t5-pixel-chat-picture/source/embedded/.build/src/peripherals/camera/cmake_install.cmake")
endif()

if(NOT CMAKE_INSTALL_LOCAL_ONLY)
  # Include the install script for the subdirectory.
  include("/Users/wuchang/TuyaOpenIDE/projects/tuya-t5-pixel-tuya-t5-pixel-chat-picture/source/embedded/.build/src/peripherals/ir/cmake_install.cmake")
endif()

if(NOT CMAKE_INSTALL_LOCAL_ONLY)
  # Include the install script for the subdirectory.
  include("/Users/wuchang/TuyaOpenIDE/projects/tuya-t5-pixel-tuya-t5-pixel-chat-picture/source/embedded/.build/src/peripherals/leds_pixel/cmake_install.cmake")
endif()

if(NOT CMAKE_INSTALL_LOCAL_ONLY)
  # Include the install script for the subdirectory.
  include("/Users/wuchang/TuyaOpenIDE/projects/tuya-t5-pixel-tuya-t5-pixel-chat-picture/source/embedded/.build/src/peripherals/imu/cmake_install.cmake")
endif()

if(NOT CMAKE_INSTALL_LOCAL_ONLY)
  # Include the install script for the subdirectory.
  include("/Users/wuchang/TuyaOpenIDE/projects/tuya-t5-pixel-tuya-t5-pixel-chat-picture/source/embedded/.build/src/peripherals/printer/cmake_install.cmake")
endif()

string(REPLACE ";" "\n" CMAKE_INSTALL_MANIFEST_CONTENT
       "${CMAKE_INSTALL_MANIFEST_FILES}")
if(CMAKE_INSTALL_LOCAL_ONLY)
  file(WRITE "/Users/wuchang/TuyaOpenIDE/projects/tuya-t5-pixel-tuya-t5-pixel-chat-picture/source/embedded/.build/src/peripherals/install_local_manifest.txt"
     "${CMAKE_INSTALL_MANIFEST_CONTENT}")
endif()
