#include "banking/banking_system.hpp"

#include <chrono>
#include <fstream>
#include <iomanip>
#include <limits>
#include <map>
#include <set>
#include <system_error>
#include <utility>

namespace banking {
namespace {

constexpr const char* kFileHeader = "BANKING_SYSTEM 1";
constexpr std::size_t kMaximumRecords = 1000000;

bool readCount(std::istream& input, std::size_t& count) {
    return static_cast<bool>(input >> count) && count <= kMaximumRecords;
}

bool hasOnlyWhitespaceRemaining(std::istream& input) {
    input >> std::ws;
    return input.eof();
}

bool nextIdAfter(std::uint64_t current, std::uint64_t& next) {
    if (current == std::numeric_limits<std::uint64_t>::max()) {
        return false;
    }
    next = current + 1;
    return true;
}

bool replaceFile(const std::filesystem::path& temporary,
                 const std::filesystem::path& destination,
                 std::string& error) {
    std::filesystem::path backup = destination;
    backup += ".bak";

    std::error_code ec;
    const bool destinationExists = std::filesystem::exists(destination, ec);
    if (ec) {
        error = "Unable to check the current data file: " + ec.message();
        return false;
    }
    const bool backupExists = std::filesystem::exists(backup, ec);
    if (ec) {
        error = "Unable to check the backup data file: " + ec.message();
        return false;
    }

    if (!destinationExists) {
        if (backupExists) {
            error = "The main data file is missing while a backup exists; load the data "
                "before saving to avoid replacing recoverable records.";
            return false;
        }
        std::filesystem::rename(temporary, destination, ec);
        if (ec) {
            error = "Unable to install the new data file: " + ec.message();
            return false;
        }
        return true;
    }

    if (backupExists) {
        if (!std::filesystem::is_regular_file(backup, ec) || ec) {
            error = "The existing backup path is not a regular file; refusing to remove it.";
            return false;
        }
        if (!std::filesystem::remove(backup, ec) || ec) {
            error = "Unable to remove the previous backup before saving: " + ec.message();
            return false;
        }
    }

    std::filesystem::rename(destination, backup, ec);
    if (ec) {
        error = "Unable to preserve the current data file as a backup: " + ec.message();
        return false;
    }

    std::filesystem::rename(temporary, destination, ec);
    if (ec) {
        std::error_code restoreError;
        std::filesystem::rename(backup, destination, restoreError);
        error = "Unable to save the data file: " + ec.message();
        if (restoreError) {
            error += "; the previous data remains in the backup, but restoring it also failed: "
                + restoreError.message();
        }
        return false;
    }

    return true;
}

bool restoreBackup(const std::filesystem::path& backup,
                   const std::filesystem::path& destination,
                   bool replaceExisting,
                   std::string& error) {
    std::filesystem::path temporary = destination;
    temporary += ".restore.tmp";

    std::error_code ec;
    const bool temporaryExists = std::filesystem::exists(temporary, ec);
    if (ec) {
        error = "Unable to check the recovery temporary file: " + ec.message();
        return false;
    }
    if (temporaryExists) {
        if (!std::filesystem::is_regular_file(temporary, ec) || ec
            || !std::filesystem::remove(temporary, ec) || ec) {
            error = "Unable to clear the previous recovery temporary file.";
            return false;
        }
    }

    std::filesystem::copy_file(backup, temporary, ec);
    if (ec) {
        error = "Unable to copy the valid backup to a recovery file: " + ec.message();
        return false;
    }

    if (replaceExisting) {
        ec.clear();
        std::filesystem::remove(destination, ec);
        if (ec) {
            error = "Unable to replace the corrupted main data file: " + ec.message();
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            return false;
        }
    }

    ec.clear();
    std::filesystem::rename(temporary, destination, ec);
    if (ec) {
        error = "Unable to install the recovered data file: " + ec.message()
            + "; the valid backup has been preserved.";
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        return false;
    }
    return true;
}

bool isMatchingTransferPair(const Transaction& outgoing,
                            const Transaction& incoming) {
    return outgoing.type == TransactionType::transferOut
        && incoming.type == TransactionType::transferIn
        && outgoing.id != std::numeric_limits<TransactionId>::max()
        && incoming.id == outgoing.id + 1
        && outgoing.accountId != outgoing.relatedAccountId
        && outgoing.accountId == incoming.relatedAccountId
        && outgoing.relatedAccountId == incoming.accountId
        && outgoing.amountCents == incoming.amountCents
        && outgoing.timestamp == incoming.timestamp;
}

bool validateTransactionHistory(const std::map<AccountId, Account>& accounts,
                                const std::map<TransactionId, Transaction>& transactions,
                                std::string& error) {
    // Version 1 writes each transfer-out immediately before its transfer-in.
    // Their consecutive IDs, reciprocal account IDs, amount and timestamp identify
    // the exact pair, even if two transfers otherwise have identical fields.
    for (const auto& entry : transactions) {
        const Transaction& transaction = entry.second;
        if (transaction.type == TransactionType::transferOut) {
            if (transaction.id == std::numeric_limits<TransactionId>::max()) {
                error = "A transfer-out record has no possible matching transfer-in ID.";
                return false;
            }
            const auto incoming = transactions.find(transaction.id + 1);
            if (incoming == transactions.end()
                || !isMatchingTransferPair(transaction, incoming->second)) {
                error = "A transfer-out record has no matching transfer-in record.";
                return false;
            }
        } else if (transaction.type == TransactionType::transferIn) {
            if (transaction.id <= 1) {
                error = "A transfer-in record has no possible matching transfer-out ID.";
                return false;
            }
            const auto outgoing = transactions.find(transaction.id - 1);
            if (outgoing == transactions.end()
                || !isMatchingTransferPair(outgoing->second, transaction)) {
                error = "A transfer-in record has no matching transfer-out record.";
                return false;
            }
        }
    }

    // Accounts are opened at zero in version 1. Replay records in transaction-ID
    // order, checking each recorded after-balance as well as the saved final value.
    std::map<AccountId, Cents> calculatedBalances;
    for (const auto& entry : accounts) {
        calculatedBalances.emplace(entry.first, 0);
    }

    for (const auto& entry : transactions) {
        const Transaction& transaction = entry.second;
        Cents& balance = calculatedBalances.at(transaction.accountId);
        switch (transaction.type) {
        case TransactionType::deposit:
        case TransactionType::transferIn:
            if (balance > std::numeric_limits<Cents>::max() - transaction.amountCents) {
                error = "Transaction history exceeds the supported account balance.";
                return false;
            }
            balance += transaction.amountCents;
            break;
        case TransactionType::withdrawal:
        case TransactionType::transferOut:
            if (balance < transaction.amountCents) {
                error = "Transaction history withdraws more than the available balance.";
                return false;
            }
            balance -= transaction.amountCents;
            break;
        }

        if (transaction.balanceAfterCents != balance) {
            error = "A transaction's recorded after-balance does not match its history.";
            return false;
        }
    }

    for (const auto& entry : accounts) {
        if (calculatedBalances.at(entry.first) != entry.second.balanceCents) {
            error = "A saved account balance does not match its transaction history.";
            return false;
        }
    }
    return true;
}

} // namespace

BankingSystem::BankingSystem(std::filesystem::path dataFile)
    : dataFile_(std::move(dataFile)) {}

bool BankingSystem::load(std::string& error) {
    std::filesystem::path backupFile = dataFile_;
    backupFile += ".bak";

    std::error_code existsError;
    const bool mainExists = std::filesystem::exists(dataFile_, existsError);
    if (existsError) {
        error = "Unable to check the data file: " + existsError.message();
        return false;
    }
    const bool backupExists = std::filesystem::exists(backupFile, existsError);
    if (existsError) {
        error = "Unable to check the backup data file: " + existsError.message();
        return false;
    }

    if (!mainExists && !backupExists) {
        error.clear();
        return true;
    }

    CustomerMap loadedCustomers;
    AccountMap loadedAccounts;
    TransactionMap loadedTransactions;
    std::string mainError;

    if (mainExists && readFile(dataFile_, loadedCustomers, loadedAccounts,
                               loadedTransactions, mainError)) {
        // The main file is valid; a backup, if present, is only a recovery copy.
    } else {
        if (mainExists && !backupExists) {
            error = "The main data file could not be loaded, and no backup is available: "
                + mainError;
            return false;
        }
        if (!backupExists) {
            error.clear();
            return true;
        }

        std::string backupError;
        loadedCustomers.clear();
        loadedAccounts.clear();
        loadedTransactions.clear();
        if (!readFile(backupFile, loadedCustomers, loadedAccounts,
                      loadedTransactions, backupError)) {
            error = (mainExists ? "The main data file is invalid (" + mainError
                                + "); the backup is also invalid: "
                                : "The main data file is missing; the backup is invalid: ")
                + backupError;
            return false;
        }

        if (!restoreBackup(backupFile, dataFile_, mainExists, error)) {
            return false;
        }
    }

    CustomerId maxCustomerId = loadedCustomers.empty() ? 0 : loadedCustomers.rbegin()->first;
    AccountId maxAccountId = loadedAccounts.empty() ? 0 : loadedAccounts.rbegin()->first;
    TransactionId maxTransactionId = loadedTransactions.empty()
        ? 0
        : loadedTransactions.rbegin()->first;
    CustomerId nextCustomer = 0;
    AccountId nextAccount = 0;
    TransactionId nextTransaction = 0;
    if (!nextIdAfter(maxCustomerId, nextCustomer)
        || !nextIdAfter(maxAccountId, nextAccount)
        || !nextIdAfter(maxTransactionId, nextTransaction)) {
        error = "The data file exhausted an identifier range.";
        return false;
    }

    customers_ = std::move(loadedCustomers);
    accounts_ = std::move(loadedAccounts);
    transactions_ = std::move(loadedTransactions);
    nextCustomerId_ = nextCustomer;
    nextAccountId_ = nextAccount;
    nextTransactionId_ = nextTransaction;
    error.clear();
    return true;
}

bool BankingSystem::readFile(const std::filesystem::path& file,
                             CustomerMap& customers,
                             AccountMap& accounts,
                             TransactionMap& transactions,
                             std::string& error) const {
    std::ifstream input(file);
    if (!input) {
        error = "Unable to open the data file for reading.";
        return false;
    }

    std::string header;
    if (!std::getline(input, header) || header != kFileHeader) {
        error = "The data file has an invalid header or unsupported version.";
        return false;
    }

    std::size_t count = 0;
    if (!(input >> header) || header != "CUSTOMERS" || !readCount(input, count)) {
        error = "The customer section in the data file is invalid.";
        return false;
    }
    for (std::size_t index = 0; index < count; ++index) {
        Customer customer;
        if (!(input >> customer.id >> std::quoted(customer.name) >> std::quoted(customer.email))
            || customer.id == 0 || customer.name.empty() || customer.email.empty()
            || !customers.emplace(customer.id, customer).second) {
            error = "The data file contains an invalid or duplicate customer record.";
            return false;
        }
    }

    if (!(input >> header) || header != "ACCOUNTS" || !readCount(input, count)) {
        error = "The account section in the data file is invalid.";
        return false;
    }
    for (std::size_t index = 0; index < count; ++index) {
        Account account;
        if (!(input >> account.id >> account.customerId >> account.balanceCents)
            || account.id == 0 || account.customerId == 0 || account.balanceCents < 0
            || !accounts.emplace(account.id, account).second) {
            error = "The data file contains an invalid or duplicate account record.";
            return false;
        }
        if (customers.count(account.customerId) == 0) {
            error = "The data file contains an account with no matching customer.";
            return false;
        }
    }

    if (!(input >> header) || header != "TRANSACTIONS" || !readCount(input, count)) {
        error = "The transaction section in the data file is invalid.";
        return false;
    }
    for (std::size_t index = 0; index < count; ++index) {
        Transaction transaction;
        std::string type;
        if (!(input >> transaction.id >> transaction.timestamp >> type >> transaction.accountId
              >> transaction.relatedAccountId >> transaction.amountCents
              >> transaction.balanceAfterCents)) {
            error = "The data file contains an incomplete transaction record.";
            return false;
        }
        if (type == "DEPOSIT") {
            transaction.type = TransactionType::deposit;
        } else if (type == "WITHDRAWAL") {
            transaction.type = TransactionType::withdrawal;
        } else if (type == "TRANSFER_OUT") {
            transaction.type = TransactionType::transferOut;
        } else if (type == "TRANSFER_IN") {
            transaction.type = TransactionType::transferIn;
        } else {
            error = "The data file contains an unknown transaction type.";
            return false;
        }
        if (transaction.id == 0 || transaction.timestamp < 0
            || accounts.count(transaction.accountId) == 0
            || transaction.amountCents <= 0 || transaction.balanceAfterCents < 0
            || !transactions.emplace(transaction.id, transaction).second) {
            error = "The data file contains an invalid or duplicate transaction record.";
            return false;
        }
        const bool isTransfer = transaction.type == TransactionType::transferOut
            || transaction.type == TransactionType::transferIn;
        if ((isTransfer && (transaction.relatedAccountId == 0
                            || accounts.count(transaction.relatedAccountId) == 0
                            || transaction.relatedAccountId == transaction.accountId))
            || (!isTransfer && transaction.relatedAccountId != 0)) {
            error = "The data file contains an invalid transaction account reference.";
            return false;
        }
    }

    if (!hasOnlyWhitespaceRemaining(input)) {
        error = "The data file contains unexpected trailing content.";
        return false;
    }

    if (!validateTransactionHistory(accounts, transactions, error)) {
        return false;
    }

    const CustomerId maxCustomerId = customers.empty() ? 0 : customers.rbegin()->first;
    const AccountId maxAccountId = accounts.empty() ? 0 : accounts.rbegin()->first;
    const TransactionId maxTransactionId = transactions.empty()
        ? 0
        : transactions.rbegin()->first;
    if (maxCustomerId == std::numeric_limits<CustomerId>::max()
        || maxAccountId == std::numeric_limits<AccountId>::max()
        || maxTransactionId == std::numeric_limits<TransactionId>::max()) {
        error = "The data file exhausted an identifier range.";
        return false;
    }

    error.clear();
    return true;
}

std::optional<CustomerId> BankingSystem::createCustomer(std::string name,
                                                        std::string email,
                                                        std::string& error) {
    if (name.find_first_not_of(" \t\r\n") == std::string::npos) {
        error = "Customer name cannot be empty.";
        return std::nullopt;
    }
    if (email.find_first_not_of(" \t\r\n") == std::string::npos) {
        error = "Customer email cannot be empty.";
        return std::nullopt;
    }
    if (nextCustomerId_ == std::numeric_limits<CustomerId>::max()) {
        error = "No more customer identifiers are available.";
        return std::nullopt;
    }

    const Customer customer{nextCustomerId_, std::move(name), std::move(email)};
    CustomerMap customers = customers_;
    customers.emplace(customer.id, customer);
    if (!commit(std::move(customers), accounts_, transactions_, error)) {
        return std::nullopt;
    }
    ++nextCustomerId_;
    error.clear();
    return customer.id;
}

bool BankingSystem::updateCustomer(CustomerId customerId,
                                   std::string name,
                                   std::string email,
                                   std::string& error) {
    const auto existing = customers_.find(customerId);
    if (existing == customers_.end()) {
        error = "Customer was not found.";
        return false;
    }
    if (name.find_first_not_of(" \t\r\n") == std::string::npos) {
        error = "Customer name cannot be empty.";
        return false;
    }
    if (email.find_first_not_of(" \t\r\n") == std::string::npos) {
        error = "Customer email cannot be empty.";
        return false;
    }

    CustomerMap customers = customers_;
    customers[customerId] = Customer{customerId, std::move(name), std::move(email)};
    if (!commit(std::move(customers), accounts_, transactions_, error)) {
        return false;
    }
    error.clear();
    return true;
}

std::optional<AccountId> BankingSystem::openAccount(CustomerId customerId,
                                                    std::string& error) {
    if (customers_.count(customerId) == 0) {
        error = "Customer was not found.";
        return std::nullopt;
    }
    if (nextAccountId_ == std::numeric_limits<AccountId>::max()) {
        error = "No more account identifiers are available.";
        return std::nullopt;
    }

    const Account account{nextAccountId_, customerId, 0};
    AccountMap accounts = accounts_;
    accounts.emplace(account.id, account);
    if (!commit(customers_, std::move(accounts), transactions_, error)) {
        return std::nullopt;
    }
    ++nextAccountId_;
    error.clear();
    return account.id;
}

bool BankingSystem::deposit(AccountId accountId, Cents amountCents, std::string& error) {
    auto found = accounts_.find(accountId);
    if (found == accounts_.end()) {
        error = "Account was not found.";
        return false;
    }
    if (amountCents <= 0) {
        error = "Amount must be greater than zero.";
        return false;
    }
    if (found->second.balanceCents > std::numeric_limits<Cents>::max() - amountCents) {
        error = "Deposit would exceed the supported balance limit.";
        return false;
    }
    if (nextTransactionId_ == std::numeric_limits<TransactionId>::max()) {
        error = "No more transaction identifiers are available.";
        return false;
    }

    AccountMap accounts = accounts_;
    Account& account = accounts.at(accountId);
    account.balanceCents += amountCents;
    TransactionMap transactions = transactions_;
    const Transaction transaction{nextTransactionId_, currentTimestamp(),
                                  TransactionType::deposit, accountId, 0,
                                  amountCents, account.balanceCents};
    transactions.emplace(transaction.id, transaction);
    if (!commit(customers_, std::move(accounts), std::move(transactions), error)) {
        return false;
    }
    ++nextTransactionId_;
    error.clear();
    return true;
}

bool BankingSystem::withdraw(AccountId accountId, Cents amountCents, std::string& error) {
    auto found = accounts_.find(accountId);
    if (found == accounts_.end()) {
        error = "Account was not found.";
        return false;
    }
    if (amountCents <= 0) {
        error = "Amount must be greater than zero.";
        return false;
    }
    if (found->second.balanceCents < amountCents) {
        error = "Insufficient funds.";
        return false;
    }
    if (nextTransactionId_ == std::numeric_limits<TransactionId>::max()) {
        error = "No more transaction identifiers are available.";
        return false;
    }

    AccountMap accounts = accounts_;
    Account& account = accounts.at(accountId);
    account.balanceCents -= amountCents;
    TransactionMap transactions = transactions_;
    const Transaction transaction{nextTransactionId_, currentTimestamp(),
                                  TransactionType::withdrawal, accountId, 0,
                                  amountCents, account.balanceCents};
    transactions.emplace(transaction.id, transaction);
    if (!commit(customers_, std::move(accounts), std::move(transactions), error)) {
        return false;
    }
    ++nextTransactionId_;
    error.clear();
    return true;
}

bool BankingSystem::transfer(AccountId fromAccountId,
                             AccountId toAccountId,
                             Cents amountCents,
                             std::string& error) {
    auto fromFound = accounts_.find(fromAccountId);
    auto toFound = accounts_.find(toAccountId);
    if (fromFound == accounts_.end() || toFound == accounts_.end()) {
        error = "Both source and destination accounts must exist.";
        return false;
    }
    if (fromAccountId == toAccountId) {
        error = "Source and destination accounts must be different.";
        return false;
    }
    if (amountCents <= 0) {
        error = "Amount must be greater than zero.";
        return false;
    }
    if (fromFound->second.balanceCents < amountCents) {
        error = "Insufficient funds.";
        return false;
    }
    if (toFound->second.balanceCents > std::numeric_limits<Cents>::max() - amountCents) {
        error = "Transfer would exceed the destination balance limit.";
        return false;
    }
    if (nextTransactionId_ > std::numeric_limits<TransactionId>::max() - 2) {
        error = "No more transaction identifiers are available.";
        return false;
    }

    AccountMap accounts = accounts_;
    Account& from = accounts.at(fromAccountId);
    Account& to = accounts.at(toAccountId);
    from.balanceCents -= amountCents;
    to.balanceCents += amountCents;

    TransactionMap transactions = transactions_;
    const std::int64_t timestamp = currentTimestamp();
    const Transaction outgoing{nextTransactionId_, timestamp,
                               TransactionType::transferOut, fromAccountId,
                               toAccountId, amountCents, from.balanceCents};
    const Transaction incoming{nextTransactionId_ + 1, timestamp,
                               TransactionType::transferIn, toAccountId,
                               fromAccountId, amountCents, to.balanceCents};
    transactions.emplace(outgoing.id, outgoing);
    transactions.emplace(incoming.id, incoming);
    if (!commit(customers_, std::move(accounts), std::move(transactions), error)) {
        return false;
    }
    nextTransactionId_ += 2;
    error.clear();
    return true;
}

std::vector<Customer> BankingSystem::customers() const {
    std::vector<Customer> result;
    result.reserve(customers_.size());
    for (const auto& entry : customers_) {
        result.push_back(entry.second);
    }
    return result;
}

std::vector<Account> BankingSystem::accounts() const {
    std::vector<Account> result;
    result.reserve(accounts_.size());
    for (const auto& entry : accounts_) {
        result.push_back(entry.second);
    }
    return result;
}

std::optional<Customer> BankingSystem::findCustomer(CustomerId customerId) const {
    const auto found = customers_.find(customerId);
    if (found == customers_.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::optional<Account> BankingSystem::findAccount(AccountId accountId) const {
    const auto found = accounts_.find(accountId);
    if (found == accounts_.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::vector<Transaction> BankingSystem::recentTransactions(AccountId accountId,
                                                           std::size_t limit) const {
    std::vector<Transaction> result;
    if (limit == 0) {
        return result;
    }
    for (auto entry = transactions_.rbegin(); entry != transactions_.rend(); ++entry) {
        if (entry->second.accountId == accountId) {
            result.push_back(entry->second);
            if (result.size() == limit) {
                break;
            }
        }
    }
    return result;
}

bool BankingSystem::save(const CustomerMap& customers,
                         const AccountMap& accounts,
                         const TransactionMap& transactions,
                         std::string& error) const {
    std::error_code ec;
    const std::filesystem::path parent = dataFile_.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            error = "Unable to create the data directory: " + ec.message();
            return false;
        }
    }

    std::filesystem::path temporary = dataFile_;
    temporary += ".tmp";
    {
        std::ofstream output(temporary, std::ios::trunc);
        if (!output) {
            error = "Unable to open the temporary data file for writing.";
            return false;
        }

        output << kFileHeader << '\n' << "CUSTOMERS " << customers.size() << '\n';
        for (const auto& entry : customers) {
            const Customer& customer = entry.second;
            output << customer.id << ' ' << std::quoted(customer.name) << ' '
                   << std::quoted(customer.email) << '\n';
        }
        output << "ACCOUNTS " << accounts.size() << '\n';
        for (const auto& entry : accounts) {
            const Account& account = entry.second;
            output << account.id << ' ' << account.customerId << ' '
                   << account.balanceCents << '\n';
        }
        output << "TRANSACTIONS " << transactions.size() << '\n';
        for (const auto& entry : transactions) {
            const Transaction& transaction = entry.second;
            output << transaction.id << ' ' << transaction.timestamp << ' '
                   << transactionTypeName(transaction.type) << ' '
                   << transaction.accountId << ' ' << transaction.relatedAccountId << ' '
                   << transaction.amountCents << ' ' << transaction.balanceAfterCents << '\n';
        }
        output.flush();
        if (!output) {
            error = "Unable to write all records to the temporary data file.";
            return false;
        }
    }

    return replaceFile(temporary, dataFile_, error);
}

bool BankingSystem::commit(CustomerMap customers,
                           AccountMap accounts,
                           TransactionMap transactions,
                           std::string& error) {
    if (!save(customers, accounts, transactions, error)) {
        return false;
    }
    customers_ = std::move(customers);
    accounts_ = std::move(accounts);
    transactions_ = std::move(transactions);
    return true;
}

std::int64_t BankingSystem::currentTimestamp() {
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

std::string transactionTypeName(TransactionType type) {
    switch (type) {
    case TransactionType::deposit:
        return "DEPOSIT";
    case TransactionType::withdrawal:
        return "WITHDRAWAL";
    case TransactionType::transferOut:
        return "TRANSFER_OUT";
    case TransactionType::transferIn:
        return "TRANSFER_IN";
    }
    return "UNKNOWN";
}

} // namespace banking
