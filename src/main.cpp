#include "banking/banking_system.hpp"

#include <charconv>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string>
#include <system_error>

namespace {

bool parseId(const std::string& text, std::uint64_t& value) {
    if (text.empty()) {
        return false;
    }
    const char* begin = text.data();
    const char* end = begin + text.size();
    const auto result = std::from_chars(begin, end, value);
    return result.ec == std::errc{} && result.ptr == end;
}

bool parseMoney(const std::string& text, banking::Cents& cents) {
    if (text.empty() || text.front() == '-' || text.front() == '+') {
        return false;
    }

    const std::size_t decimal = text.find('.');
    if (decimal != std::string::npos && text.find('.', decimal + 1) != std::string::npos) {
        return false;
    }
    const std::string wholeText = decimal == std::string::npos
        ? text
        : text.substr(0, decimal);
    const std::string fractionText = decimal == std::string::npos
        ? std::string{}
        : text.substr(decimal + 1);
    if (wholeText.empty() || fractionText.size() > 2) {
        return false;
    }

    std::uint64_t whole = 0;
    if (!parseId(wholeText, whole)) {
        return false;
    }
    unsigned int fraction = 0;
    if (!fractionText.empty()) {
        const char* begin = fractionText.data();
        const char* end = begin + fractionText.size();
        const auto result = std::from_chars(begin, end, fraction);
        if (result.ec != std::errc{} || result.ptr != end) {
            return false;
        }
        if (fractionText.size() == 1) {
            fraction *= 10;
        }
    }

    const auto maxCents = static_cast<std::uint64_t>(
        std::numeric_limits<banking::Cents>::max());
    if (whole > (maxCents - fraction) / 100) {
        return false;
    }

    cents = static_cast<banking::Cents>(whole * 100 + fraction);
    return true;
}

void printMoney(banking::Cents cents) {
    std::cout << '$' << cents / 100 << '.' << std::setw(2) << std::setfill('0')
              << cents % 100 << std::setfill(' ');
}

bool readLine(const std::string& prompt, std::string& value) {
    std::cout << prompt;
    return static_cast<bool>(std::getline(std::cin, value));
}

bool readId(const std::string& prompt, std::uint64_t& value) {
    std::string text;
    if (!readLine(prompt, text)) {
        return false;
    }
    if (!parseId(text, value) || value == 0) {
        std::cout << "Enter a valid positive numeric ID.\n";
        value = 0;
    }
    return true;
}

bool readAmount(banking::Cents& amount) {
    std::string text;
    if (!readLine("Amount (e.g. 125.50): $", text)) {
        return false;
    }
    if (!parseMoney(text, amount) || amount <= 0) {
        std::cout << "Enter a positive amount with no more than two decimal places.\n";
        amount = 0;
    }
    return true;
}

void printMenu() {
    std::cout << "\nBanking System\n"
              << "1. Register customer\n"
              << "2. Open account\n"
              << "3. Deposit\n"
              << "4. Withdraw\n"
              << "5. Transfer funds\n"
              << "6. List accounts\n"
              << "7. View recent account transactions\n"
              << "8. List customers\n"
              << "9. Search customer by ID\n"
              << "10. Update customer details\n"
              << "0. Exit\n";
}

void printCustomerDetails(const banking::BankingSystem& system,
                          const banking::Customer& customer) {
    std::cout << "\nCustomer Details\n"
              << "Customer ID: " << customer.id << '\n'
              << "Full name: " << customer.name << '\n'
              << "Email address: " << customer.email << '\n'
              << "Accounts\n";

    bool hasAccounts = false;
    for (const banking::Account& account : system.accounts()) {
        if (account.customerId != customer.id) {
            continue;
        }
        hasAccounts = true;
        std::cout << "Account " << account.id << " | Balance ";
        printMoney(account.balanceCents);
        std::cout << '\n';
    }
    if (!hasAccounts) {
        std::cout << "This customer has no accounts.\n";
    }
}

void printCustomers(const banking::BankingSystem& system) {
    const auto customers = system.customers();
    if (customers.empty()) {
        std::cout << "No customers are registered.\n";
        return;
    }

    std::cout << "\nRegistered Customers\n";
    for (const banking::Customer& customer : customers) {
        std::cout << "Customer " << customer.id << " | " << customer.name
                  << " | " << customer.email << '\n';
    }
}

void printAccounts(const banking::BankingSystem& system) {
    const auto accounts = system.accounts();
    if (accounts.empty()) {
        std::cout << "No accounts have been opened yet.\n";
        return;
    }

    std::cout << "\nAccounts\n";
    for (const banking::Account& account : accounts) {
        const auto customer = system.findCustomer(account.customerId);
        std::cout << "Account " << account.id << " | Customer " << account.customerId;
        if (customer.has_value()) {
            std::cout << " (" << customer->name << ')';
        }
        std::cout << " | Balance ";
        printMoney(account.balanceCents);
        std::cout << '\n';
    }
}

bool performAmountAction(banking::BankingSystem& system, bool isDeposit) {
    std::uint64_t accountId = 0;
    banking::Cents amount = 0;
    if (!readId("Account ID: ", accountId) || !readAmount(amount)) {
        return false;
    }
    if (accountId == 0 || amount == 0) {
        return true;
    }

    std::string error;
    const bool succeeded = isDeposit
        ? system.deposit(accountId, amount, error)
        : system.withdraw(accountId, amount, error);
    if (!succeeded) {
        std::cout << "Operation failed: " << error << '\n';
        return true;
    }
    std::cout << (isDeposit ? "Deposit" : "Withdrawal") << " completed. New balance: ";
    printMoney(system.findAccount(accountId)->balanceCents);
    std::cout << '\n';
    return true;
}

} // namespace

int main() {
    banking::BankingSystem system{"bank-data.db"};
    std::string error;
    if (!system.load(error)) {
        std::cerr << "Unable to load banking data: " << error << '\n';
        return 1;
    }

    std::cout << "Local banking simulator. Records are stored in bank-data.db.\n";
    std::string choiceText;
    while (true) {
        printMenu();
        if (!readLine("Select an option: ", choiceText)) {
            break;
        }

        unsigned int choice = 99;
        const char* begin = choiceText.data();
        const char* end = begin + choiceText.size();
        const auto parsed = std::from_chars(begin, end, choice);
        if (choiceText.empty() || parsed.ec != std::errc{} || parsed.ptr != end) {
            std::cout << "Choose a menu number from 0 to 10.\n";
            continue;
        }

        if (choice == 0) {
            std::cout << "Goodbye.\n";
            break;
        }
        if (choice == 1) {
            std::string name;
            std::string email;
            if (!readLine("Customer name: ", name) || !readLine("Customer email: ", email)) {
                break;
            }
            const auto id = system.createCustomer(name, email, error);
            if (!id.has_value()) {
                std::cout << "Registration failed: " << error << '\n';
            } else {
                std::cout << "Customer registered. Customer ID: " << *id << '\n';
            }
        } else if (choice == 2) {
            std::uint64_t customerId = 0;
            if (!readId("Customer ID: ", customerId)) {
                break;
            }
            if (customerId == 0) {
                continue;
            }
            const auto id = system.openAccount(customerId, error);
            if (!id.has_value()) {
                std::cout << "Account could not be opened: " << error << '\n';
            } else {
                std::cout << "Account opened. Account ID: " << *id << '\n';
            }
        } else if (choice == 3 || choice == 4) {
            if (!performAmountAction(system, choice == 3)) {
                break;
            }
        } else if (choice == 5) {
            std::uint64_t fromId = 0;
            std::uint64_t toId = 0;
            banking::Cents amount = 0;
            if (!readId("Source account ID: ", fromId)
                || !readId("Destination account ID: ", toId)
                || !readAmount(amount)) {
                break;
            }
            if (fromId == 0 || toId == 0 || amount == 0) {
                continue;
            }
            if (!system.transfer(fromId, toId, amount, error)) {
                std::cout << "Transfer failed: " << error << '\n';
            } else {
                std::cout << "Transfer completed.\n";
            }
        } else if (choice == 6) {
            printAccounts(system);
        } else if (choice == 7) {
            std::uint64_t accountId = 0;
            if (!readId("Account ID: ", accountId)) {
                break;
            }
            if (accountId == 0) {
                continue;
            }
            if (!system.findAccount(accountId).has_value()) {
                std::cout << "Account was not found.\n";
                continue;
            }
            const auto history = system.recentTransactions(accountId);
            if (history.empty()) {
                std::cout << "This account has no transactions.\n";
                continue;
            }
            for (const banking::Transaction& transaction : history) {
                std::cout << "Transaction " << transaction.id << " | "
                          << banking::transactionTypeName(transaction.type) << " | ";
                printMoney(transaction.amountCents);
                std::cout << " | Balance ";
                printMoney(transaction.balanceAfterCents);
                if (transaction.relatedAccountId != 0) {
                    std::cout << " | Related account " << transaction.relatedAccountId;
                }
                std::cout << " | Unix time " << transaction.timestamp << '\n';
            }
        } else if (choice == 8) {
            printCustomers(system);
        } else if (choice == 9) {
            std::uint64_t customerId = 0;
            if (!readId("Customer ID: ", customerId)) {
                break;
            }
            if (customerId == 0) {
                continue;
            }
            const auto customer = system.findCustomer(customerId);
            if (!customer.has_value()) {
                std::cout << "Customer was not found.\n";
                continue;
            }
            printCustomerDetails(system, *customer);
        } else if (choice == 10) {
            std::uint64_t customerId = 0;
            std::string name;
            std::string email;
            if (!readId("Customer ID: ", customerId)) {
                break;
            }
            if (customerId == 0) {
                continue;
            }
            if (!system.findCustomer(customerId).has_value()) {
                std::cout << "Customer was not found.\n";
                continue;
            }
            if (!readLine("New full name: ", name) || !readLine("New email address: ", email)) {
                break;
            }
            if (!system.updateCustomer(customerId, name, email, error)) {
                std::cout << "Customer update failed: " << error << '\n';
            } else {
                std::cout << "Customer details updated.\n";
            }
        } else {
            std::cout << "Choose a menu number from 0 to 10.\n";
        }
    }

    return 0;
}
