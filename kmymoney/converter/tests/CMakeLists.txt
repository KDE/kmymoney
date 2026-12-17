include(ECMAddTests)

file(GLOB tests_sources "*-test.cpp")
# the statement reader needs its dialogs and wizards
list(FILTER tests_sources EXCLUDE REGEX "/statementreader-test\\.cpp$")
kmm_add_tests(${tests_sources}
  LINK_LIBRARIES
    Qt::Core
    Qt::Test
    kmm_testutils
    kmm_testutilities
    converter
)

kmm_add_tests(statementreader-test.cpp
  LINK_LIBRARIES
    Qt::Core
    Qt::Test
    converter
    newinvestmentwizard
    newaccountwizard
    views # between the wizards: it needs those below and is needed by the one above
    newloanwizard
    wizardpages
    endingbalancedlg
    kmm_base_dialogs
    kmm_extended_dialogs
    kmm_menus
    kmymoney_common
)
