#include "banking/banking_system.hpp"

#include <chrono>
#include <filesystem>
#include <iostream>
#include <limits>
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

std::filesystem::path temporaryDataFile() {
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path()
        / ("banking-system-test-" + std::to_string(nonce) + ".db");
}

void removeDataFiles(const std::filesystem::path& path) {
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    std::filesystem::remove(path.string() + ".tmp", ignored);
    std::filesystem::remove(path.string() + ".bak", ignored);
}

void testAccountOperationsAndPersistence() {
    const auto dataFile = temporaryDataFile();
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
            removeDataFiles(dataFile);
            return;
        }
        customerId = *customer;

        const auto first = system.openAccount(customerId, error);
        const auto second = system.openAccount(customerId, error);
        check(first.has_value() && second.has_value(), "customer can open accounts");
        if (!first || !second) {
            removeDataFiles(dataFile);
            return;
        }
        firstAccountId = *first;
        secondAccountId = *second;

        check(system.deposit(firstAccountId, 10000, error), "deposit succeeds");
        check(system.withdraw(firstAccountId, 2500, error), "withdrawal succeeds");
        check(system.transfer(firstAccountId, secondAccountId, 3000, error),
              "fund transfer succeeds");
        check(system.findAccount(firstAccountId)->balanceCents == 4500,
              "source balance reflects deposit, withdrawal, and transfer");
        check(system.findAccount(secondAccountId)->balanceCents == 3000,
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
        check(reloaded.findAccount(firstAccountId)->balanceCents == 4500,
              "account balances persist across reload");
        check(reloaded.findAccount(secondAccountId)->balanceCents == 3000,
              "transferred funds persist across reload");
        check(reloaded.recentTransactions(secondAccountId).size() == 1,
              "incoming transfer history persists across reload");
    }

    removeDataFiles(dataFile);
}

void testInvalidOperationsDoNotChangeBalances() {
    const auto dataFile = temporaryDataFile();
    std::string error;
    banking::BankingSystem system{dataFile};
    check(system.load(error), "validation test starts with an empty bank");
    const auto customerId = system.createCustomer("Sara Ali", "sara@example.test", error);
    if (!customerId) {
        removeDataFiles(dataFile);
        return;
    }
    const auto firstAccount = system.openAccount(*customerId, error);
    const auto secondAccount = system.openAccount(*customerId, error);
    const auto overflowAccount = system.openAccount(*customerId, error);
    if (!firstAccount || !secondAccount || !overflowAccount) {
        removeDataFiles(dataFile);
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
    check(system.findAccount(*firstAccount)->balanceCents == 0
              && system.findAccount(*secondAccount)->balanceCents == 0,
          "rejected operations leave balances unchanged");
    check(system.recentTransactions(*firstAccount).empty(),
          "rejected operations do not create transactions");

    removeDataFiles(dataFile);
}

} // namespace

int main() {
    testAccountOperationsAndPersistence();
    testInvalidOperationsDoNotChangeBalances();
    std::cout << checks - failures << '/' << checks << " checks passed.\n";
    return failures == 0 ? 0 : 1;
}
