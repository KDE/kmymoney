kmm_add_tests(test-fixtransactionratesdlg.cpp
    GUI
    LINK_LIBRARIES
        Qt::Test
        Qt::Widgets
        kmm_extended_dialogs
        kmm_mymoney
)

kmm_add_tests(test-pricedlg.cpp
    GUI
    LINK_LIBRARIES
        Qt::Test
        Qt::Widgets
        kmm_extended_dialogs
        kmm_mymoney
)
