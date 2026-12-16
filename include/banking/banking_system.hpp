#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace banking {

using CustomerId = std::uint64_t;
using AccountId = std::uint64_t;
using TransactionId = std::uint64_t;
using Cents = std::int64_t;

struct Customer {
    CustomerId id = 0;
    std::string name;
    std::string email;
};

struct Account {
    AccountId id = 0;
    CustomerId customerId = 0;
    Cents balanceCents = 0;
};

enum class TransactionType {
    deposit,
    withdrawal,
    transferOut,
    transferIn
};

struct Transaction {
    TransactionId id = 0;
    std::int64_t timestamp = 0;
    TransactionType type = TransactionType::deposit;
    AccountId accountId = 0;
    AccountId relatedAccountId = 0;
    Cents amountCents = 0;
    Cents balanceAfterCents = 0;
};

class BankingSystem {
public:
    explicit BankingSystem(std::filesystem::path dataFile);

    bool load(std::string& error);
    std::optional<CustomerId> createCustomer(std::string name,
                                              std::string email,
                                              std::string& error);
    bool updateCustomer(CustomerId customerId,
                        std::string name,
                        std::string email,
                        std::string& error);
    std::optional<AccountId> openAccount(CustomerId customerId, std::string& error);
    bool deposit(AccountId accountId, Cents amountCents, std::string& error);
    bool withdraw(AccountId accountId, Cents amountCents, std::string& error);
    bool transfer(AccountId fromAccountId,
                  AccountId toAccountId,
                  Cents amountCents,
                  std::string& error);

    std::vector<Customer> customers() const;
    std::vector<Account> accounts() const;
    std::optional<Customer> findCustomer(CustomerId customerId) const;
    std::optional<Account> findAccount(AccountId accountId) const;
    std::vector<Transaction> recentTransactions(AccountId accountId,
                                                std::size_t limit = 10) const;

private:
    using CustomerMap = std::map<CustomerId, Customer>;
    using AccountMap = std::map<AccountId, Account>;
    using TransactionMap = std::map<TransactionId, Transaction>;

    bool save(const CustomerMap& customers,
              const AccountMap& accounts,
              const TransactionMap& transactions,
              std::string& error) const;
    bool readFile(const std::filesystem::path& file,
                  CustomerMap& customers,
                  AccountMap& accounts,
                  TransactionMap& transactions,
                  std::string& error) const;
    bool commit(CustomerMap customers,
                AccountMap accounts,
                TransactionMap transactions,
                std::string& error);
    static std::int64_t currentTimestamp();

    std::filesystem::path dataFile_;
    CustomerMap customers_;
    AccountMap accounts_;
    TransactionMap transactions_;
    CustomerId nextCustomerId_ = 1;
    AccountId nextAccountId_ = 1;
    TransactionId nextTransactionId_ = 1;
};

std::string transactionTypeName(TransactionType type);

} // namespace banking
