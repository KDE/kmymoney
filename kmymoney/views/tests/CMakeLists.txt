# the function under test does not need the rest of the views
add_library(exchangeratetooltip STATIC ../exchangeratetooltip.cpp)
target_include_directories(exchangeratetooltip PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(exchangeratetooltip PUBLIC
  Qt::Core
  Qt::Widgets
  KF${QT_MAJOR_VERSION}::I18n
  kmm_mymoney
  kmm_widgets
)

file(GLOB tests_sources "test-*.cpp")
kmm_add_tests(${tests_sources}
  LINK_LIBRARIES
    Qt::Core
    Qt::Widgets
    Qt::Test
    kmm_testutils
    exchangeratetooltip
)
