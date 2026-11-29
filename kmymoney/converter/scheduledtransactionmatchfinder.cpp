/*
    KMyMoney transaction importing module - searches for a matching scheduled transaction

    SPDX-FileCopyrightText: 2012 Lukasz Maszczynski <lukasz@maszczynski.net>
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "scheduledtransactionmatchfinder.h"

#include <QDate>
#include <QDebug>

#include "kmymoneyutils.h"
#include "mymoneyfile.h"
#include "mymoneyschedule.h"

ScheduledTransactionMatchFinder::ScheduledTransactionMatchFinder(const MyMoneyAccount& account, int matchWindow)
    : TransactionMatchFinder(matchWindow)
    , m_account(account)
{
}

TransactionMatchFinder::MatchResult ScheduledTransactionMatchFinder::findNextMatch()
{
    // Discard the previous match so exhaustion leaves no result to retrieve.
    resetMatch();
    findMatchInMatchCandidatesList();
    return matchResult;
}

void ScheduledTransactionMatchFinder::createListOfMatchCandidates()
{
    listOfMatchCandidates = MyMoneyFile::instance()->scheduleList(m_account.id());
    m_nextCandidate = 0;
    qDebug() << "Considering" << listOfMatchCandidates.size() << "schedule(s) for matching the transaction";
}

void ScheduledTransactionMatchFinder::findMatchInMatchCandidatesList()
{
    while (m_nextCandidate < listOfMatchCandidates.size()) {
        // Advance before checking the candidate so the next search starts after it.
        const auto& schedule = listOfMatchCandidates.at(m_nextCandidate++);
        if (schedule.isFinished()) {
            continue;
        }
        QDate nextDueDate = schedule.nextDueDate();
        bool nextDueDateWithinMatchWindowRange =
            (nextDueDate >= importedTransaction.postDate().addDays(-m_matchWindow)) && (nextDueDate <= importedTransaction.postDate().addDays(m_matchWindow));
        if (schedule.isOverdue() || nextDueDateWithinMatchWindowRange) {
            MyMoneyTransaction scheduledTransaction = KMyMoneyUtils::scheduledTransaction(schedule);

            findMatchingSplit(scheduledTransaction, schedule.variation());
            if (matchResult != MatchNotFound) {
                matchedSchedule.reset(new MyMoneySchedule(schedule));
                return;
            }
        }
    }
}
