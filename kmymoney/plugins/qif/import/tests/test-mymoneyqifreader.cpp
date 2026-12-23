/*
    SPDX-FileCopyrightText: 2026 Ralf Habacker <ralf.habacker@freenet.de>
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <KLocalizedString>
#include <QApplication>
#include <QDialog>
#include <QFile>
#include <QPushButton>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>
#include <QTimer>
#include <QUrl>

#include "mymoneyaccount.h"
#include "mymoneyenums.h"
#include "mymoneyfile.h"
#include "mymoneyqifreader.h"
#include "mymoneysecurity.h"
#include "mymoneysplit.h"
#include "mymoneystatement.h"
#include "mymoneytransaction.h"

class MyMoneyQifReaderTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void importsStatementBalance();
    void booksSelfTransferAgainstCashAdjustments();
    void reimportDoesNotSeeSelfTransferAsOpeningBalance();
    void keepsUnmarkedOpeningBalancesAccount();
    void cancelOnInvalidDateAbortsImport_data();
    void cancelOnInvalidDateAbortsImport();
    void datesNewAccountsFromTheirFirstTransaction();
    void readsContribXAndWithdrwXLikeXInAndXOut();
    void investmentEntryTransfersToAccountInBrackets();

private:
    void resetFile();
    QList<MyMoneyStatement> readSelfTransferFile();
};

void MyMoneyQifReaderTest::initTestCase()
{
    // keep the test away from the configuration of the user
    QStandardPaths::setTestModeEnabled(true);
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    KLocalizedString::setApplicationDomain(QByteArrayLiteral("kmymoney"));

    resetFile();
}

void MyMoneyQifReaderTest::resetFile()
{
    auto file = MyMoneyFile::instance();
    file->unload();

    MyMoneyFileTransaction ft;
    file->addCurrency(MyMoneySecurity("USD", "US Dollar", "$"));
    file->setBaseCurrency(file->currency("USD"));
    ft.commit();
}

void MyMoneyQifReaderTest::importsStatementBalance()
{
    MyMoneyQifReader reader;

    reader.setInputDateFormat("%d/%m/%yyyy");
    reader.setURL(QUrl::fromLocalFile(QFINDTESTDATA("data/bug-337405.qif")));

    QSignalSpy statementsSpy(&reader, &MyMoneyQifReader::statementsReady);

    QVERIFY(statementsSpy.isValid());
    QVERIFY(reader.startImport());

    QTRY_COMPARE(statementsSpy.count(), 1);

    const auto statements = statementsSpy.at(0).at(0).value<QList<MyMoneyStatement>>();

    QCOMPARE(statements.count(), 1);

    const auto& statement = statements.constFirst();

    qDebug() << "balance:" << statement.m_closingBalance.toString();

    QCOMPARE(statement.m_closingBalance, MyMoneyMoney(123456, 100));

    QCOMPARE(statement.m_dateEnd, QDate(2025, 12, 31));
}

QList<MyMoneyStatement> MyMoneyQifReaderTest::readSelfTransferFile()
{
    MyMoneyQifReader reader;

    reader.setInputDateFormat("%d/%m/%yyyy");
    reader.setURL(QUrl::fromLocalFile(QFINDTESTDATA("data/bug-530420.qif")));

    QSignalSpy statementsSpy(&reader, &MyMoneyQifReader::statementsReady);

    if (!reader.startImport() || (statementsSpy.isEmpty() && !statementsSpy.wait()))
        return {};

    return statementsSpy.at(0).at(0).value<QList<MyMoneyStatement>>();
}

void MyMoneyQifReaderTest::booksSelfTransferAgainstCashAdjustments()
{
    resetFile();

    const auto statements = readSelfTransferFile();
    QCOMPARE(statements.count(), 1);

    const auto transactions = statements.constFirst().m_listTransactions;
    QCOMPARE(transactions.count(), 4);

    const auto file = MyMoneyFile::instance();
    const auto adjustments = file->subAccountByName(file->equity(), QStringLiteral("Cash Adjustments"));
    QVERIFY(!adjustments.id().isEmpty());
    QCOMPARE(adjustments.accountType(), eMyMoney::Account::Type::Equity);
    QVERIFY(file->openingBalanceAccount(file->baseCurrency()).id() != adjustments.id());

    // XIn and XOut naming their own account must not post both sides to the brokerage account
    const QList<MyMoneyMoney> amounts{MyMoneyMoney(500, 1), MyMoneyMoney(-20, 1), MyMoneyMoney(30, 1)};
    for (int i = 0; i < amounts.count(); ++i) {
        const auto& transaction = transactions.at(i);
        QCOMPARE(transaction.m_amount, amounts.at(i));
        QCOMPARE(transaction.m_listSplits.count(), 1);

        const auto& split = transaction.m_listSplits.constFirst();
        QCOMPARE(split.m_amount, -amounts.at(i));
        QCOMPARE(split.m_accountId, adjustments.id());
        QVERIFY(adjustments.openingDate() <= transaction.m_datePosted);
    }

    // not even if the user deletes the opening balances account
    MyMoneyFileTransaction ft;
    file->removeAccount(file->openingBalanceAccount(file->baseCurrency()));
    ft.commit();
    QVERIFY(file->openingBalanceAccount(file->baseCurrency()).id() != adjustments.id());

    // a transfer from another account is not affected
    QCOMPARE(transactions.at(3).m_listSplits.constFirst().m_accountId, file->accountByName("TestChecking").id());
}

void MyMoneyQifReaderTest::reimportDoesNotSeeSelfTransferAsOpeningBalance()
{
    resetFile();

    const auto statements = readSelfTransferFile();
    QCOMPARE(statements.count(), 1);

    const auto file = MyMoneyFile::instance();
    const auto brokerageId = file->accountByName(file->accountByName("TestInvest").brokerageName()).id();
    QVERIFY(!brokerageId.isEmpty());

    // enter the transactions into the file, as the statement reader does
    MyMoneyFileTransaction ft;
    for (const auto& imported : statements.constFirst().m_listTransactions) {
        MyMoneyTransaction transaction;
        transaction.setPostDate(imported.m_datePosted);
        transaction.setCommodity(file->baseCurrency().id());

        const auto addSplit = [&](const QString& accountId, const MyMoneyMoney& amount) {
            MyMoneySplit split;
            split.setAccountId(accountId);
            split.setValue(amount);
            split.setShares(amount);
            transaction.addSplit(split);
        };
        addSplit(brokerageId, imported.m_amount);
        for (const auto& split : imported.m_listSplits)
            addSplit(split.m_accountId, split.m_amount);
        file->addTransaction(transaction);
    }
    ft.commit();

    // the importer reports a conflicting opening balance in a modal message box
    int messageBoxes = 0;
    QTimer closer;
    connect(&closer, &QTimer::timeout, this, [&]() {
        if (auto box = QApplication::activeModalWidget()) {
            ++messageBoxes;
            box->close();
        }
    });
    closer.start(50);

    QCOMPARE(readSelfTransferFile().count(), 1);
    QCOMPARE(messageBoxes, 0);

    // this is also what QIF export and reports rely on
    QVERIFY(file->openingBalanceTransaction(file->account(brokerageId)).isEmpty());
}

void MyMoneyQifReaderTest::keepsUnmarkedOpeningBalancesAccount()
{
    resetFile();

    // older or anonymized files can have an opening balances account with another name and without marker
    const auto file = MyMoneyFile::instance();
    MyMoneyAccount opening;
    opening.setName(QStringLiteral("Renamed"));
    opening.setAccountType(eMyMoney::Account::Type::Equity);
    opening.setCurrencyId(file->baseCurrency().id());

    MyMoneyFileTransaction ft;
    auto equity = file->equity();
    file->addAccount(opening, equity);
    ft.commit();

    const auto statements = readSelfTransferFile();
    QCOMPARE(statements.count(), 1);

    QVERIFY(statements.constFirst().m_listTransactions.constFirst().m_listSplits.constFirst().m_accountId != opening.id());

    QCOMPARE(file->openingBalanceAccount(file->baseCurrency()).id(), opening.id());
}

void MyMoneyQifReaderTest::cancelOnInvalidDateAbortsImport_data()
{
    QTest::addColumn<QString>("fileName");

    // each file has a valid entry followed by two with an invalid date
    QTest::newRow("bank") << QStringLiteral("data/bug-530559.qif");
    QTest::newRow("investment") << QStringLiteral("data/bug-530559-investment.qif");
}

void MyMoneyQifReaderTest::cancelOnInvalidDateAbortsImport()
{
    QFETCH(QString, fileName);
    resetFile();

    // press "Cancel" in every dialog which shows up
    int dialogs = 0;
    QTimer timer;
    connect(&timer, &QTimer::timeout, this, [&]() {
        const auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        const auto buttons = dialog->findChildren<QPushButton*>();
        for (const auto& button : buttons) {
            if (button->text().remove(QLatin1Char('&')) == QLatin1String("Cancel")) {
                ++dialogs;
                button->click();
                return;
            }
        }
        dialog->reject();
    });
    timer.start(50);

    MyMoneyQifReader reader;
    reader.setInputDateFormat("%d/%m/%yyyy");
    reader.setURL(QUrl::fromLocalFile(QFINDTESTDATA(fileName)));

    QSignalSpy statementsSpy(&reader, &MyMoneyQifReader::statementsReady);
    QVERIFY(reader.startImport());
    QTRY_COMPARE(statementsSpy.count(), 1);

    QCOMPARE(dialogs, 1);
    QVERIFY(statementsSpy.at(0).at(0).value<QList<MyMoneyStatement>>().isEmpty());
}

void MyMoneyQifReaderTest::datesNewAccountsFromTheirFirstTransaction()
{
    resetFile();

    const auto file = MyMoneyFile::instance();
    MyMoneyAccount existing;
    existing.setName(QStringLiteral("Existing"));
    existing.setAccountType(eMyMoney::Account::Type::Checkings);
    existing.setCurrencyId(file->baseCurrency().id());
    existing.setOpeningDate(QDate(2024, 1, 1));

    MyMoneyFileTransaction ft;
    auto asset = file->asset();
    file->addAccount(existing, asset);
    ft.commit();

    MyMoneyQifReader reader;
    reader.setInputDateFormat("%d/%m/%yyyy");
    reader.setURL(QUrl::fromLocalFile(QFINDTESTDATA("data/bug-280127.qif")));

    QSignalSpy statementsSpy(&reader, &MyMoneyQifReader::statementsReady);

    QVERIFY(reader.startImport());
    QTRY_COMPARE(statementsSpy.count(), 1);

    const auto openingDate = [file](const char* name) {
        return file->accountByName(QString::fromLatin1(name)).openingDate();
    };

    // its own entries, the earliest one coming last in the file
    QCOMPARE(openingDate("Checking"), QDate(2018, 2, 1));
    // an account which is only the target of a transfer
    QCOMPARE(openingDate("Savings"), QDate(2019, 1, 2));
    // an opening balance in the file decides the date
    QCOMPARE(openingDate("WithBalance"), QDate(2021, 1, 1));
    // the cash of an investment account is kept in its brokerage account
    QCOMPARE(openingDate("Invest"), QDate(2017, 3, 7));
    QCOMPARE(openingDate("Invest (Brokerage)"), QDate(2017, 3, 7));
    QCOMPARE(openingDate("Funding"), QDate(2017, 3, 7));
    // an account which was there before the import is left alone
    QCOMPARE(openingDate("Existing"), QDate(2024, 1, 1));
}

void MyMoneyQifReaderTest::readsContribXAndWithdrwXLikeXInAndXOut()
{
    // reads a file into a new engine and describes each imported entry
    // by account names and amounts, so that two files can be compared
    const auto read = [this](const QString& fileName) {
        resetFile();
        MyMoneyQifReader reader;
        reader.setInputDateFormat("%d/%m/%yyyy");
        reader.setURL(QUrl::fromLocalFile(QFINDTESTDATA(fileName)));

        QSignalSpy statementsSpy(&reader, &MyMoneyQifReader::statementsReady);
        QStringList entries;
        if (!reader.startImport() || (statementsSpy.isEmpty() && !statementsSpy.wait()))
            return entries;

        const auto file = MyMoneyFile::instance();
        const auto amount = [](const MyMoneyMoney& value) {
            return QString::number(value.toDouble(), 'f', 2);
        };
        const auto statements = statementsSpy.at(0).at(0).value<QList<MyMoneyStatement>>();
        for (const auto& statement : statements) {
            for (const auto& transaction : statement.m_listTransactions) {
                auto entry = QStringLiteral("%1 %2 %3 %4")
                                 .arg(file->account(statement.m_accountId).name(),
                                      transaction.m_datePosted.toString(Qt::ISODate),
                                      amount(transaction.m_amount),
                                      transaction.m_eAction == eMyMoney::Transaction::Action::None ? QStringLiteral("none") : QStringLiteral("other"));
                for (const auto& split : transaction.m_listSplits)
                    entry += QStringLiteral(" | %1 %2").arg(file->account(split.m_accountId).name(), amount(split.m_amount));
                entries.append(entry);
            }
        }
        return entries;
    };

    const auto contribWithdrw = read(QStringLiteral("data/bug-377818.qif"));
    const auto xinXout = read(QStringLiteral("data/bug-377818-xin-xout.qif"));

    QCOMPARE(contribWithdrw, xinXout);

    // each is booked once, from the investment side. The bank side of the
    // contribution names the investment account and is not imported.
    QCOMPARE(
        contribWithdrw,
        QStringList({QStringLiteral("Broker 2020-03-05 300.00 none | Checking -300.00"), QStringLiteral("Broker 2020-03-09 -120.00 none | Checking 120.00")}));
}

void MyMoneyQifReaderTest::investmentEntryTransfersToAccountInBrackets()
{
    resetFile();

    MyMoneyQifReader reader;
    reader.setInputDateFormat("%d/%m/%yyyy");
    reader.setURL(QUrl::fromLocalFile(QFINDTESTDATA("data/bug-530824.qif")));

    QSignalSpy statementsSpy(&reader, &MyMoneyQifReader::statementsReady);
    QVERIFY(reader.startImport());
    QTRY_COMPARE(statementsSpy.count(), 1);

    const auto statements = statementsSpy.at(0).at(0).value<QList<MyMoneyStatement>>();
    QCOMPARE(statements.count(), 1);
    const auto transactions = statements.constFirst().m_listTransactions;
    QCOMPARE(transactions.count(), 6);

    // an account in brackets is a transfer, with or without the X in the action
    for (int i = 0; i < 2; ++i) {
        QCOMPARE(transactions.at(i).m_strBrokerageAccount, QStringLiteral("Savings"));
        QCOMPARE(transactions.at(i).m_strInterestCategory, QStringLiteral("Dividend"));
    }
    const auto savings = MyMoneyFile::instance()->accountByName(QStringLiteral("Savings"));
    QVERIFY(!savings.id().isEmpty());
    QVERIFY(savings.isAssetLiability());

    // a category without brackets stays a category
    QCOMPARE(transactions.at(2).m_strBrokerageAccount, QStringLiteral("Invest (Brokerage)"));
    QCOMPARE(transactions.at(2).m_strInterestCategory, QStringLiteral("Fund Income"));

    // entries which only move cash keep it in the brokerage account,
    // the account in brackets is the other side
    for (int i = 3; i < 6; ++i) {
        QCOMPARE(transactions.at(i).m_strBrokerageAccount, QStringLiteral("Invest (Brokerage)"));
        QCOMPARE(transactions.at(i).m_listSplits.count(), 1);
        QCOMPARE(transactions.at(i).m_listSplits.constFirst().m_accountId, savings.id());
    }
}

QTEST_MAIN(MyMoneyQifReaderTest)

#include "test-mymoneyqifreader.moc"
