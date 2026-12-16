#include "banking/banking_system.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>

namespace {

int failures = 0;
int checks = 0;

void check(bool condition, const std::string& description) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << description << '\n';
    } else {
        std::cout << "PASS: " << description << '\n';
    }
}

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path()
            / ("banking-system-test-" + std::to_string(nonce));
        std::filesystem::create_directories(path_);
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }

    const std::filesystem::path& path() const noexcept {
        return path_;
    }

private:
    std::filesystem::path path_;
};

bool writeTextFile(const std::filesystem::path& path, const std::string& contents) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output << contents;
    return static_cast<bool>(output);
}

std::string readTextFile(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    std::ostringstream contents;
    contents << input.rdbuf();
    return contents.str();
}

std::string makeDatabase(const std::string& accountRows,
                         std::size_t accountCount,
                         const std::string& transactionRows,
                         std::size_t transactionCount) {
    return "BANKING_SYSTEM 1\n"
        "CUSTOMERS 1\n"
        "1 \"Integrity Test\" \"integrity@example.test\"\n"
        "ACCOUNTS " + std::to_string(accountCount) + "\n"
        + accountRows
        + "TRANSACTIONS " + std::to_string(transactionCount) + "\n"
        + transactionRows;
}

void checkHistoryRejected(const std::string& description, const std::string& database) {
    const TemporaryDirectory temporaryDirectory;
    const auto dataFile = temporaryDirectory.path() / "bank.db";
    check(writeTextFile(dataFile, database), description + ": fixture is written");

    std::string error;
    banking::BankingSystem system{dataFile};
    check(!system.load(error) && !error.empty(), description);
}

void testAccountOperationsAndPersistence() {
    const TemporaryDirectory temporaryDirectory;
    const auto dataFile = temporaryDirectory.path() / "bank.db";
    std::string error;
    banking::CustomerId customerId = 0;
    banking::AccountId firstAccountId = 0;
    banking::AccountId secondAccountId = 0;

    {
        banking::BankingSystem system{dataFile};
        check(system.load(error), "a missing data file starts as an empty bank");
        const auto customer = system.createCustomer("Amina Khan", "amina@example.test", error);
        check(customer.has_value(), "customer registration succeeds");
        if (!customer) {
            return;
        }
        customerId = *customer;

        const auto first = system.openAccount(customerId, error);
        const auto second = system.openAccount(customerId, error);
        check(first.has_value() && second.has_value(), "customer can open accounts");
        if (!first || !second) {
            return;
        }
        firstAccountId = *first;
        secondAccountId = *second;

        check(system.deposit(firstAccountId, 10000, error), "deposit succeeds");
        check(system.withdraw(firstAccountId, 2500, error), "withdrawal succeeds");
        check(system.transfer(firstAccountId, secondAccountId, 3000, error),
              "fund transfer succeeds");
        const auto source = system.findAccount(firstAccountId);
        const auto destination = system.findAccount(secondAccountId);
        check(source && source->balanceCents == 4500,
              "source balance reflects deposit, withdrawal, and transfer");
        check(destination && destination->balanceCents == 3000,
              "destination balance reflects incoming transfer");
        check(system.recentTransactions(firstAccountId).size() == 3,
              "account history includes its own outgoing and cash transactions");
        check(system.recentTransactions(firstAccountId, 0).empty(),
              "zero transaction-history limit returns no records");
    }

    {
        banking::BankingSystem reloaded{dataFile};
        check(reloaded.load(error), "saved bank data reloads successfully");
        check(reloaded.findCustomer(customerId).has_value(), "customer persists across reload");
        const auto source = reloaded.findAccount(firstAccountId);
        const auto destination = reloaded.findAccount(secondAccountId);
        check(source && source->balanceCents == 4500,
              "account balances persist across reload");
        check(destination && destination->balanceCents == 3000,
              "transferred funds persist across reload");
        check(reloaded.recentTransactions(secondAccountId).size() == 1,
              "incoming transfer history persists across reload");
    }
}

void testCustomerUpdatesPreserveRelatedData() {
    const TemporaryDirectory temporaryDirectory;
    const auto dataFile = temporaryDirectory.path() / "bank.db";
    std::string error;
    banking::BankingSystem system{dataFile};
    check(system.load(error), "customer-update test starts with an empty bank");

    const auto customerId = system.createCustomer("Nadia Ali", "nadia@example.test", error);
    if (!customerId) {
        check(false, "customer-update fixture customer is created");
        return;
    }
    const auto firstAccountId = system.openAccount(*customerId, error);
    const auto secondAccountId = system.openAccount(*customerId, error);
    if (!firstAccountId || !secondAccountId
        || !system.deposit(*firstAccountId, 10000, error)
        || !system.transfer(*firstAccountId, *secondAccountId, 2500, error)) {
        check(false, "customer-update fixture accounts and transaction history are created");
        return;
    }

    check(system.updateCustomer(*customerId, "Nadia Rahman", "nadia@example.test", error),
          "customer name can be updated");
    auto customer = system.findCustomer(*customerId);
    check(customer && customer->id == *customerId && customer->name == "Nadia Rahman"
              && customer->email == "nadia@example.test",
          "name update preserves the customer ID and email");

    check(system.updateCustomer(*customerId, "Nadia Rahman", "nadia.rahman@example.test", error),
          "customer email can be updated");
    customer = system.findCustomer(*customerId);
    check(customer && customer->id == *customerId && customer->name == "Nadia Rahman"
              && customer->email == "nadia.rahman@example.test",
          "email update preserves the customer ID and name");

    check(!system.updateCustomer(999, "Unknown Customer", "unknown@example.test", error)
              && error == "Customer was not found.",
          "updating a nonexistent customer is rejected clearly");
    check(!system.updateCustomer(*customerId, " \t ", "valid@example.test", error),
          "blank customer name is rejected");
    check(!system.updateCustomer(*customerId, "Nadia Rahman", " \t ", error),
          "blank customer email is rejected");

    const auto firstAccount = system.findAccount(*firstAccountId);
    const auto secondAccount = system.findAccount(*secondAccountId);
    const auto firstHistory = system.recentTransactions(*firstAccountId);
    const auto secondHistory = system.recentTransactions(*secondAccountId);
    check(firstAccount && firstAccount->customerId == *customerId
              && firstAccount->balanceCents == 7500
              && secondAccount && secondAccount->customerId == *customerId
              && secondAccount->balanceCents == 2500,
          "customer update preserves both account relationships and balances");
    check(firstHistory.size() == 2 && firstHistory[0].type == banking::TransactionType::transferOut
              && firstHistory[1].type == banking::TransactionType::deposit
              && secondHistory.size() == 1
              && secondHistory[0].type == banking::TransactionType::transferIn,
          "customer update preserves transaction histories");

    const std::string savedData = readTextFile(dataFile);
    banking::BankingSystem reloaded{dataFile};
    check(reloaded.load(error), "updated customer database reloads successfully");
    customer = reloaded.findCustomer(*customerId);
    check(customer && customer->name == "Nadia Rahman"
              && customer->email == "nadia.rahman@example.test",
          "updated name and email persist after reload");
    const auto reloadedFirstAccount = reloaded.findAccount(*firstAccountId);
    const auto reloadedSecondAccount = reloaded.findAccount(*secondAccountId);
    check(reloadedFirstAccount && reloadedFirstAccount->customerId == *customerId
              && reloadedSecondAccount && reloadedSecondAccount->customerId == *customerId
              && reloaded.recentTransactions(*firstAccountId).size() == 2
              && reloaded.recentTransactions(*secondAccountId).size() == 1,
          "account links and transaction histories persist after customer update");

    const auto blockedTemporaryFile = std::filesystem::path(dataFile.string() + ".tmp");
    std::error_code ec;
    const bool blockerCreated = std::filesystem::create_directory(blockedTemporaryFile, ec);
    check(blockerCreated && !ec, "directory blocks the customer-update save file");
    check(!reloaded.updateCustomer(*customerId, "Unsaved Name", "unsaved@example.test", error)
              && !error.empty(),
          "customer update reports a storage failure");
    customer = reloaded.findCustomer(*customerId);
    check(customer && customer->name == "Nadia Rahman"
              && customer->email == "nadia.rahman@example.test",
          "failed customer save leaves in-memory customer details unchanged");
    check(readTextFile(dataFile) == savedData,
          "failed customer save leaves persisted database unchanged");
}

void testInvalidOperationsDoNotChangeBalances() {
    const TemporaryDirectory temporaryDirectory;
    const auto dataFile = temporaryDirectory.path() / "bank.db";
    std::string error;
    banking::BankingSystem system{dataFile};
    check(system.load(error), "validation test starts with an empty bank");
    const auto customerId = system.createCustomer("Sara Ali", "sara@example.test", error);
    if (!customerId) {
        return;
    }
    const auto firstAccount = system.openAccount(*customerId, error);
    const auto secondAccount = system.openAccount(*customerId, error);
    const auto overflowAccount = system.openAccount(*customerId, error);
    if (!firstAccount || !secondAccount || !overflowAccount) {
        return;
    }

    check(!system.createCustomer("  ", "blank@example.test", error),
          "blank customer name is rejected");
    check(!system.deposit(*firstAccount, 0, error), "zero deposit is rejected");
    check(!system.withdraw(*firstAccount, 1, error), "overdraft is rejected");
    check(!system.transfer(*firstAccount, *firstAccount, 1, error),
          "transfer to the same account is rejected");
    check(!system.transfer(*firstAccount, *secondAccount, 1, error),
          "transfer without sufficient funds is rejected");
    check(system.deposit(*overflowAccount, std::numeric_limits<banking::Cents>::max(), error),
          "maximum supported balance can be recorded without overflow");
    check(!system.deposit(*overflowAccount, 1, error),
          "deposit exceeding the supported balance limit is rejected");
    const auto first = system.findAccount(*firstAccount);
    const auto second = system.findAccount(*secondAccount);
    check(first && second && first->balanceCents == 0 && second->balanceCents == 0,
          "rejected operations leave balances unchanged");
    check(system.recentTransactions(*firstAccount).empty(),
          "rejected operations do not create transactions");
}

void testRecoveryWhenMainFileIsMissing() {
    const TemporaryDirectory temporaryDirectory;
    const auto dataFile = temporaryDirectory.path() / "bank.db";
    const auto backupFile = std::filesystem::path(dataFile.string() + ".bak");
    std::string error;
    banking::CustomerId customerId = 0;
    banking::AccountId accountId = 0;
    {
        banking::BankingSystem original{dataFile};
        check(original.load(error), "missing-main fixture starts as a new bank");
        const auto customer = original.createCustomer("Lina Noor", "lina@example.test", error);
        if (!customer) {
            check(false, "fixture customer is created");
            return;
        }
        customerId = *customer;
        const auto account = original.openAccount(customerId, error);
        if (!account || !original.deposit(*account, 7650, error)) {
            check(false, "fixture account and balance are saved");
            return;
        }
        accountId = *account;
    }

    std::error_code ec;
    std::filesystem::copy_file(dataFile, backupFile,
                               std::filesystem::copy_options::overwrite_existing, ec);
    check(!ec, "valid main database is copied into a backup fixture");
    std::filesystem::remove(dataFile, ec);
    check(!ec && !std::filesystem::exists(dataFile), "main database is removed for recovery test");

    banking::BankingSystem recovered{dataFile};
    check(recovered.load(error), "valid backup recovers a missing main database");
    const auto customer = recovered.findCustomer(customerId);
    const auto account = recovered.findAccount(accountId);
    check(customer && account && account->balanceCents == 7650,
          "recovered customer and account data are available");
    check(std::filesystem::exists(dataFile), "recovery restores the main database file");
    check(std::filesystem::exists(backupFile), "recovery preserves its valid backup");
}

void testRecoveryWhenMainFileIsCorrupted() {
    const TemporaryDirectory temporaryDirectory;
    const auto dataFile = temporaryDirectory.path() / "bank.db";
    const auto backupFile = std::filesystem::path(dataFile.string() + ".bak");
    std::string error;
    banking::AccountId accountId = 0;
    {
        banking::BankingSystem original{dataFile};
        check(original.load(error), "corrupt-main fixture starts as a new bank");
        const auto customer = original.createCustomer("Maya Iqbal", "maya@example.test", error);
        if (!customer) {
            check(false, "fixture customer is created");
            return;
        }
        const auto account = original.openAccount(*customer, error);
        if (!account || !original.deposit(*account, 9825, error)) {
            check(false, "fixture account and balance are saved");
            return;
        }
        accountId = *account;
    }

    std::error_code ec;
    std::filesystem::copy_file(dataFile, backupFile,
                               std::filesystem::copy_options::overwrite_existing, ec);
    check(!ec, "valid main database is copied into a backup fixture");
    check(writeTextFile(dataFile, "BANKING_SYSTEM 1\nCUSTOMERS broken\n"),
          "main database is replaced with malformed content");

    banking::BankingSystem recovered{dataFile};
    check(recovered.load(error), "valid backup recovers a corrupted main database");
    const auto account = recovered.findAccount(accountId);
    check(account && account->balanceCents == 9825,
          "backup account balance is restored in memory");
    check(readTextFile(dataFile) == readTextFile(backupFile),
          "corrupted main file is replaced with the valid backup contents");
}

void testMissingAndInvalidBackupsFailSafely() {
    std::string error;
    {
        const TemporaryDirectory temporaryDirectory;
        const auto dataFile = temporaryDirectory.path() / "bank.db";
        banking::BankingSystem empty{dataFile};
        check(empty.load(error), "no main file and no backup starts a new empty database");
        check(empty.createCustomer("New Customer", "new@example.test", error).has_value(),
              "new database can be saved when no backup exists");
    }

    {
        const TemporaryDirectory temporaryDirectory;
        const auto dataFile = temporaryDirectory.path() / "bank.db";
        const std::string invalidMain = "not a banking database\n";
        check(writeTextFile(dataFile, invalidMain), "invalid main fixture is written");
        banking::BankingSystem noBackup{dataFile};
        check(!noBackup.load(error) && !error.empty(),
              "corrupted main with no backup reports an error");
        check(noBackup.customers().empty() && readTextFile(dataFile) == invalidMain,
              "corrupted main is preserved and not treated as an empty bank");
    }

    {
        const TemporaryDirectory temporaryDirectory;
        const auto dataFile = temporaryDirectory.path() / "bank.db";
        const auto backupFile = std::filesystem::path(dataFile.string() + ".bak");
        const std::string invalidBackup = "truncated backup data\n";
        check(writeTextFile(backupFile, invalidBackup), "invalid backup fixture is written");
        banking::BankingSystem invalidBackupSystem{dataFile};
        check(!invalidBackupSystem.load(error) && !error.empty(),
              "missing main with invalid backup reports an error");
        check(!std::filesystem::exists(dataFile)
                  && readTextFile(backupFile) == invalidBackup
                  && invalidBackupSystem.customers().empty(),
              "invalid backup is preserved without creating an empty main database");
    }
}

void testRepeatedSavesAfterRecovery() {
    const TemporaryDirectory temporaryDirectory;
    const auto dataFile = temporaryDirectory.path() / "bank.db";
    const auto backupFile = std::filesystem::path(dataFile.string() + ".bak");
    std::string error;
    banking::AccountId accountId = 0;
    {
        banking::BankingSystem original{dataFile};
        check(original.load(error), "repeat-save fixture starts as a new bank");
        const auto customer = original.createCustomer("Noor Ali", "noor@example.test", error);
        if (!customer) {
            check(false, "fixture customer is created");
            return;
        }
        const auto account = original.openAccount(*customer, error);
        if (!account || !original.deposit(*account, 20000, error)) {
            check(false, "fixture account and balance are saved");
            return;
        }
        accountId = *account;
    }

    std::error_code ec;
    std::filesystem::copy_file(dataFile, backupFile,
                               std::filesystem::copy_options::overwrite_existing, ec);
    check(!ec, "repeated-save fixture backup is created");
    std::filesystem::remove(dataFile, ec);
    check(!ec, "repeated-save fixture main file is removed");

    banking::BankingSystem recovered{dataFile};
    check(recovered.load(error), "repeated-save fixture recovers from backup");
    check(recovered.deposit(accountId, 500, error), "first save after recovery succeeds");
    check(recovered.deposit(accountId, 250, error), "next save replaces the stale backup");
    const auto balance = recovered.findAccount(accountId);
    check(balance && balance->balanceCents == 20750,
          "repeated saves retain the latest account balance");

    banking::BankingSystem reloaded{dataFile};
    check(reloaded.load(error), "repeatedly saved database reloads");
    const auto persistedBalance = reloaded.findAccount(accountId);
    check(persistedBalance && persistedBalance->balanceCents == 20750,
          "latest balance survives restart after recovery");
}

void testStorageFailurePreservesExistingData() {
    const TemporaryDirectory temporaryDirectory;
    const auto dataFile = temporaryDirectory.path() / "bank.db";
    const auto temporaryFile = std::filesystem::path(dataFile.string() + ".tmp");
    std::string error;
    banking::AccountId accountId = 0;
    banking::BankingSystem system{dataFile};
    check(system.load(error), "storage-failure fixture starts as a new bank");
    const auto customer = system.createCustomer("Ava Shah", "ava@example.test", error);
    if (!customer) {
        check(false, "fixture customer is created");
        return;
    }
    const auto account = system.openAccount(*customer, error);
    if (!account || !system.deposit(*account, 4000, error)) {
        check(false, "fixture account and balance are saved");
        return;
    }
    accountId = *account;
    const std::string originalContents = readTextFile(dataFile);

    std::error_code ec;
    const bool blockerCreated = std::filesystem::create_directory(temporaryFile, ec);
    check(blockerCreated && !ec, "directory blocks creation of the save temporary file");
    check(!system.deposit(accountId, 100, error) && !error.empty(),
          "write failure is reported to the caller");
    const auto unchangedBalance = system.findAccount(accountId);
    check(unchangedBalance && unchangedBalance->balanceCents == 4000,
          "failed save does not update in-memory balances");
    check(readTextFile(dataFile) == originalContents,
          "failed save leaves the existing main database unchanged");

    banking::BankingSystem reloaded{dataFile};
    check(reloaded.load(error), "existing data remains readable after the failed save");
    const auto persistedBalance = reloaded.findAccount(accountId);
    check(persistedBalance && persistedBalance->balanceCents == 4000,
          "failed save does not silently lose persisted balance");
}

void testPreviouslySavedFormatRemainsCompatible() {
    const TemporaryDirectory temporaryDirectory;
    const auto dataFile = temporaryDirectory.path() / "bank.db";
    const std::string legacyData =
        "BANKING_SYSTEM 1\n"
        "CUSTOMERS 1\n"
        "1 \"Legacy Customer\" \"legacy@example.test\"\n"
        "ACCOUNTS 1\n"
        "1 1 12345\n"
        "TRANSACTIONS 1\n"
        "1 1730000000 DEPOSIT 1 0 12345 12345\n";
    check(writeTextFile(dataFile, legacyData), "existing version-1 data fixture is written");

    std::string error;
    banking::BankingSystem system{dataFile};
    check(system.load(error), "previously saved version-1 format still loads");
    const auto customer = system.findCustomer(1);
    const auto account = system.findAccount(1);
    check(customer && customer->name == "Legacy Customer"
              && account && account->balanceCents == 12345,
          "legacy customer and account fields remain intact");
}

void testSemanticReplayAcceptsValidHistories() {
    const TemporaryDirectory temporaryDirectory;
    const auto dataFile = temporaryDirectory.path() / "bank.db";
    const std::string depositWithdrawal = makeDatabase(
        "1 1 750\n", 1,
        "1 100 DEPOSIT 1 0 1000 1000\n"
        "2 101 WITHDRAWAL 1 0 250 750\n", 2);
    check(writeTextFile(dataFile, depositWithdrawal),
          "valid deposit and withdrawal history fixture is written");
    std::string error;
    banking::BankingSystem bank{dataFile};
    check(bank.load(error), "valid deposit and withdrawal history passes replay");
    const auto account = bank.findAccount(1);
    check(account && account->balanceCents == 750,
          "replay produces the saved deposit and withdrawal balance");

    const auto transferFile = temporaryDirectory.path() / "transfers.db";
    const std::string repeatedTransfers = makeDatabase(
        "1 1 800\n2 1 200\n", 2,
        "1 499 DEPOSIT 1 0 1000 1000\n"
        "2 500 TRANSFER_OUT 1 2 100 900\n"
        "3 500 TRANSFER_IN 2 1 100 100\n"
        "4 500 TRANSFER_OUT 1 2 100 800\n"
        "5 500 TRANSFER_IN 2 1 100 200\n", 5);
    check(writeTextFile(transferFile, repeatedTransfers),
          "valid repeated-transfer history fixture is written");
    banking::BankingSystem transfers{transferFile};
    check(transfers.load(error), "matching consecutive transfer pairs pass replay");
    const auto source = transfers.findAccount(1);
    const auto destination = transfers.findAccount(2);
    check(source && destination && source->balanceCents == 800
              && destination->balanceCents == 200,
          "two identical transfers are replayed as distinct pairs");
}

void testSemanticReplayRejectsInconsistentRecords() {
    checkHistoryRejected("saved account balance disagrees with the transaction history",
        makeDatabase("1 1 99\n", 1,
                     "1 100 DEPOSIT 1 0 100 100\n", 1));
    checkHistoryRejected("transaction balanceAfterCents disagrees with replay",
        makeDatabase("1 1 100\n", 1,
                     "1 100 DEPOSIT 1 0 100 99\n", 1));
    checkHistoryRejected("withdrawal exceeds the available balance",
        makeDatabase("1 1 0\n", 1,
                     "1 100 WITHDRAWAL 1 0 100 0\n", 1));
    checkHistoryRejected("transfer-out is missing its transfer-in record",
        makeDatabase("1 1 100\n2 1 0\n", 2,
                     "1 100 DEPOSIT 1 0 200 200\n"
                     "2 101 TRANSFER_OUT 1 2 100 100\n", 2));
    checkHistoryRejected("transfer-in is missing its transfer-out record",
        makeDatabase("1 1 0\n2 1 100\n", 2,
                     "1 101 TRANSFER_IN 2 1 100 100\n", 1));
    checkHistoryRejected("transfer pair amounts do not match",
        makeDatabase("1 1 100\n2 1 99\n", 2,
                     "1 100 DEPOSIT 1 0 200 200\n"
                     "2 101 TRANSFER_OUT 1 2 100 100\n"
                     "3 101 TRANSFER_IN 2 1 99 99\n", 3));
    checkHistoryRejected("transfer pair account references are not reciprocal",
        makeDatabase("1 1 100\n2 1 0\n3 1 100\n", 3,
                     "1 100 DEPOSIT 1 0 200 200\n"
                     "2 101 TRANSFER_OUT 1 2 100 100\n"
                     "3 101 TRANSFER_IN 3 1 100 100\n", 3));
    checkHistoryRejected("transfer pair timestamps do not match",
        makeDatabase("1 1 100\n2 1 100\n", 2,
                     "1 100 DEPOSIT 1 0 200 200\n"
                     "2 101 TRANSFER_OUT 1 2 100 100\n"
                     "3 102 TRANSFER_IN 2 1 100 100\n", 3));
    checkHistoryRejected("self-transfer records are rejected",
        makeDatabase("1 1 100\n", 1,
                     "1 100 DEPOSIT 1 0 200 200\n"
                     "2 101 TRANSFER_OUT 1 1 100 100\n"
                     "3 101 TRANSFER_IN 1 1 100 200\n", 3));
}

void testSemanticInconsistencyUsesOnlyAValidBackup() {
    const TemporaryDirectory temporaryDirectory;
    const auto dataFile = temporaryDirectory.path() / "bank.db";
    const auto backupFile = std::filesystem::path(dataFile.string() + ".bak");
    const std::string validBackup = makeDatabase(
        "1 1 750\n", 1,
        "1 100 DEPOSIT 1 0 1000 1000\n"
        "2 101 WITHDRAWAL 1 0 250 750\n", 2);
    const std::string inconsistentMain = makeDatabase(
        "1 1 751\n", 1,
        "1 100 DEPOSIT 1 0 1000 1000\n"
        "2 101 WITHDRAWAL 1 0 250 750\n", 2);
    check(writeTextFile(backupFile, validBackup), "semantically valid backup fixture is written");
    check(writeTextFile(dataFile, inconsistentMain),
          "structurally valid but inconsistent main fixture is written");

    std::string error;
    banking::BankingSystem recovered{dataFile};
    check(recovered.load(error), "valid backup is used when main fails semantic replay");
    const auto account = recovered.findAccount(1);
    check(account && account->balanceCents == 750,
          "recovery preserves the consistent balance from the backup");
    check(readTextFile(dataFile) == validBackup,
          "main file is replaced by the semantically valid backup");
}

void testBothSemanticallyInvalidFilesAreRejected() {
    const TemporaryDirectory temporaryDirectory;
    const auto dataFile = temporaryDirectory.path() / "bank.db";
    const auto backupFile = std::filesystem::path(dataFile.string() + ".bak");
    const std::string inconsistentMain = makeDatabase(
        "1 1 101\n", 1,
        "1 100 DEPOSIT 1 0 100 100\n", 1);
    const std::string inconsistentBackup = makeDatabase(
        "1 1 100\n", 1,
        "1 100 DEPOSIT 1 0 100 99\n", 1);
    check(writeTextFile(dataFile, inconsistentMain), "inconsistent main fixture is written");
    check(writeTextFile(backupFile, inconsistentBackup), "inconsistent backup fixture is written");

    std::string error;
    banking::BankingSystem bank{dataFile};
    check(!bank.load(error) && !error.empty(),
          "inconsistent main and backup files are both rejected");
    check(bank.accounts().empty() && readTextFile(dataFile) == inconsistentMain
              && readTextFile(backupFile) == inconsistentBackup,
          "failed validation preserves both files and does not load inconsistent balances");
}

} // namespace

int main() {
    testAccountOperationsAndPersistence();
    testCustomerUpdatesPreserveRelatedData();
    testInvalidOperationsDoNotChangeBalances();
    testRecoveryWhenMainFileIsMissing();
    testRecoveryWhenMainFileIsCorrupted();
    testMissingAndInvalidBackupsFailSafely();
    testRepeatedSavesAfterRecovery();
    testStorageFailurePreservesExistingData();
    testPreviouslySavedFormatRemainsCompatible();
    testSemanticReplayAcceptsValidHistories();
    testSemanticReplayRejectsInconsistentRecords();
    testSemanticInconsistencyUsesOnlyAValidBackup();
    testBothSemanticallyInvalidFilesAreRejected();
    std::cout << checks - failures << '/' << checks << " checks passed.\n";
    return failures == 0 ? 0 : 1;
}
