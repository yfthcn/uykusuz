# 3.22 tabanı Ubuntu 22.04'ten beri her hedef dağıtımda var; "...4.4" aralığı
# güncel CMake'te (4.4.2, Tem 2026) en yeni politika setini açar, eski
# CMake'te ise sessizce kendi sürümüne düşer.
cmake_minimum_required(VERSION 3.22...4.4)

# The version (and the repository) has a single source: kunye.toml. It
# reaches the code through src/Version.h.in; no .cpp carries a version string.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/kunye.toml" UYKUSUZ_KUNYE_VERSION
     REGEX "^version = \"[0-9]+\\.[0-9]+\\.[0-9]+\"$" LIMIT_COUNT 1)
string(REGEX REPLACE "^version = \"([0-9.]+)\"$" "\\1"
       UYKUSUZ_KUNYE_VERSION "${UYKUSUZ_KUNYE_VERSION}")
if(NOT UYKUSUZ_KUNYE_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "kunye.toml: no 'version = \"X.Y.Z\"' line")
endif()
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/kunye.toml" UYKUSUZ_KUNYE_REPO
     REGEX "^repository = \"https://github.com/[^\"]+\"$" LIMIT_COUNT 1)
string(REGEX REPLACE "^repository = \"https://github.com/([^\"]+)\"$" "\\1"
       UYKUSUZ_KUNYE_REPO "${UYKUSUZ_KUNYE_REPO}")
if(UYKUSUZ_KUNYE_REPO STREQUAL "")
    message(FATAL_ERROR "kunye.toml: no 'repository = \"https://github.com/...\"' line")
endif()
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/kunye.toml" UYKUSUZ_KUNYE_HOMEPAGE
     REGEX "^homepage = \"https://[^\"]+\"$" LIMIT_COUNT 1)
string(REGEX REPLACE "^homepage = \"(https://[^\"]+)\"$" "\\1"
       UYKUSUZ_KUNYE_HOMEPAGE "${UYKUSUZ_KUNYE_HOMEPAGE}")
if(UYKUSUZ_KUNYE_HOMEPAGE STREQUAL "")
    message(FATAL_ERROR "kunye.toml: no 'homepage = \"https://...\"' line")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS kunye.toml)
project(uykusuz VERSION ${UYKUSUZ_KUNYE_VERSION} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# Qt sürüm tabanı 6.4: dağıtım LTS gerçeği (Ubuntu 24.04 / Debian 12 = 6.4.2).
# Kod en son kararlı seriye (6.11, Ağu 2026) kadar tek kaynaktan derlenir;
# 6.5'te gelen <QtTypes> gibi başlıklar bilinçli olarak KULLANILMAZ — taban
# ilanıyla gerçek gereksinim ayrışırsa configure geçer, derleme kırılır.
find_package(Qt6 6.4 REQUIRED COMPONENTS Core Widgets DBus Svg Network Test)

set(UYKUSUZ_HOMEPAGE "${UYKUSUZ_KUNYE_HOMEPAGE}")
set(UYKUSUZ_REPO     "${UYKUSUZ_KUNYE_REPO}")
configure_file(src/Version.h.in ${CMAKE_CURRENT_BINARY_DIR}/Version.h @ONLY)
# Man page and the install payload (`uykusuz install` writes these files from
# the binary itself).
configure_file(packaging/uykusuz.1.in ${CMAKE_CURRENT_BINARY_DIR}/uykusuz.1 @ONLY)
configure_file(resources/install.qrc.in ${CMAKE_CURRENT_BINARY_DIR}/install.qrc @ONLY)

# Uygulama ve testlerin paylaştığı platform-bağımsız çekirdek.
set(UYKUSUZ_CORE_SOURCES
    src/ArgSplit.cpp
    src/Autostart.cpp
    src/BatteryGuard.cpp
    src/BatteryMonitor.cpp
    src/CliOptions.cpp
    src/FlatToml.cpp
    src/InhibitBackend.cpp
    src/InhibitorController.cpp
    src/Installer.cpp
    src/IpcServer.cpp
    src/LangCode.cpp
    src/LinuxBackend.cpp
    src/PathRegistry.cpp
    src/ProcUtil.cpp
    src/SelfPath.cpp
    src/SettingsStore.cpp
    src/StatusReader.cpp
    src/UpdateCheck.cpp
    src/TextSanitize.cpp
    src/TimeParse.cpp
    src/Translator.cpp
    src/Uninstaller.cpp
)

# Uyarılar açık ve sıfırda tutulur. Sertleştirme bayrakları Ubuntu'da gcc
# varsayılanlarından zaten geliyor; burada açıkça yazılması Arch/Manjaro gibi
# varsayılanı farklı dağıtımlarda da aynı korumayı garanti eder.
# -Wconversion/-Wsign-conversion: bu projenin en pahalı hatası bir daraltma
# dönüşümüydü (qint64 süre -> int milisaniye). Açık static_cast'i bu bayraklar
# yakalamaz, ama örtük olanları yakalar ve aynı ailedeki 5 daraltmayı zaten
# gösterdi. Sıfırda tutulur.
set(UYKUSUZ_WARNINGS -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion)
set(UYKUSUZ_HARDENING -fstack-protector-strong -D_FORTIFY_SOURCE=2)
set(UYKUSUZ_LINK_HARDENING -Wl,-z,relro -Wl,-z,now)

add_executable(uykusuz
    src/main.cpp
    src/MainWindow.cpp
    src/Notifier.cpp
    ${UYKUSUZ_CORE_SOURCES}
    resources/icons.qrc
    ${CMAKE_CURRENT_BINARY_DIR}/install.qrc
)

target_include_directories(uykusuz PRIVATE src ${CMAKE_CURRENT_BINARY_DIR})
target_compile_options(uykusuz PRIVATE ${UYKUSUZ_WARNINGS})
target_link_libraries(uykusuz PRIVATE
    Qt6::Core
    Qt6::Widgets
    Qt6::DBus
    Qt6::Svg        # SVG ikonlar qrc'den yükleniyor: imageformat eklentisinin
                    # paketlemeye dahil edilmesini bu bağımlılık sağlıyor
    Qt6::Network    # QLocalServer/QLocalSocket (single-instance IPC) and
                    # QNetworkAccessManager (update check)
)

# _FORTIFY_SOURCE yalnızca optimizasyon açıkken anlamlı; Debug'da uyarı üretir.
target_compile_options(uykusuz PRIVATE
    $<$<NOT:$<CONFIG:Debug>>:${UYKUSUZ_HARDENING}>)
target_link_options(uykusuz PRIVATE ${UYKUSUZ_LINK_HARDENING})

# ---- testler ----
enable_testing()
add_executable(uykusuz_tests
    tests/uykusuz_tests.cpp
    ${UYKUSUZ_CORE_SOURCES}
    src/Notifier.cpp     # tepsi yedeği yolu (QSystemTrayIcon -> Widgets)
    resources/icons.qrc
    ${CMAKE_CURRENT_BINARY_DIR}/install.qrc
)
target_include_directories(uykusuz_tests PRIVATE src ${CMAKE_CURRENT_BINARY_DIR})
# The künye/registry consistency test reads kunye.toml from the source tree.
target_compile_definitions(uykusuz_tests PRIVATE UYKUSUZ_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_options(uykusuz_tests PRIVATE ${UYKUSUZ_WARNINGS})
target_link_libraries(uykusuz_tests PRIVATE
    Qt6::Core
    Qt6::Widgets    # Notifier (QSystemTrayIcon); test hiç pencere açmaz
    Qt6::DBus       # InhibitorController -> LinuxBackend
    Qt6::Network
    Qt6::Test
)
add_test(NAME uykusuz_tests COMMAND uykusuz_tests)
# CLI sözleşmesi (çıkış kodları, sarılan komutun yaşam döngüsü) gerçek
# ikiliyle sınanır; logind'e ulaşılamayan ortamda engel gerektiren kısım atlanır.
add_test(NAME cli_contract
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_contract.sh $<TARGET_FILE:uykusuz>)
set_tests_properties(cli_contract PROPERTIES SKIP_RETURN_CODE 77)
# install -> paths -> uninstall (with a running GUI) on a throwaway HOME.
add_test(NAME install_roundtrip
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/install_roundtrip.sh $<TARGET_FILE:uykusuz>)
set_tests_properties(install_roundtrip PROPERTIES TIMEOUT 120)
