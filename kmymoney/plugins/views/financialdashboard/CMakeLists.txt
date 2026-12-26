configure_file(financialdashboard.json.cmake financialdashboard.json @ONLY)

set(financialdashboard_SOURCES
  financialdashboard.cpp
  financialdashboard.h
)

qt_add_resources(financialdashboard_SOURCES financialdashboard.qrc)
kmymoney_add_plugin(financialdashboard SOURCES ${financialdashboard_SOURCES})

target_link_libraries(financialdashboard
  PUBLIC
    kmm_plugin
    kmm_settings
    kmm_widgets
    KF${QT_MAJOR_VERSION}::CoreAddons
    KF${QT_MAJOR_VERSION}::I18n
    Qt${QT_MAJOR_VERSION}::Gui
    Qt${QT_MAJOR_VERSION}::Widgets
)
