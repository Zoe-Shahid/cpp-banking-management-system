# C++ Banking Management System

A terminal-based banking simulator written in C++17. It manages customer records and accounts, supports common account transactions, and stores its data locally so it can be loaded again on the next run.

This project is intended for learning and portfolio demonstration. It is not connected to a real bank and is not designed for production financial use.

## Features

- Register customers and view a customer list.
- Search for a customer by ID and display their contact details and accounts.
- Update a customer's name and email while preserving the customer ID and account relationships.
- Open accounts for registered customers. New accounts start with a zero balance.
- Deposit, withdraw, and transfer funds between accounts.
- View account balances and recent transaction history.
- Validate account operations, database records, transaction histories, and paired transfer records.
- Save records locally and recover from a valid backup when the main database is missing or invalid.

## Technologies

- C++17
- CMake 3.16 or later
- CTest for automated tests
- The C++ standard library; no third-party libraries are required

## Project structure

```text
.
├── CMakeLists.txt
├── include/
│   └── banking/
│       └── banking_system.hpp
├── src/
│   ├── banking_system.cpp
│   └── main.cpp
└── tests/
    ├── banking_tests.cpp
    └── customer_viewing_cli_test.cmake
```

`banking_core` contains the banking and persistence logic. `banking-system` is the terminal application. The tests cover the core operations and exercise customer viewing and updates through the command-line interface.

## Prerequisites

- CMake 3.16 or newer
- A C++17-capable compiler, such as GCC, Clang, or MSVC
- A CMake-supported build tool or generator, such as Ninja, Make, or Visual Studio

## Build

Run these commands from the repository root.

Linux or WSL (Bash):

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --config Release --parallel
```

Windows (PowerShell):

```powershell
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --config Release --parallel
```

The application executable is written to the build directory. With a single-configuration generator, it is typically `build/banking-system` on Linux or macOS and `build/banking-system.exe` on Windows. With a multi-configuration generator such as Visual Studio, it is typically under `build/Release/`.

### Installation

The current CMake configuration does not define `install()` rules, so CMake does not install the executable or headers. Run the executable from the build output instead.

## Run the application

Run the executable from the repository root so the default database is created there.

Linux or macOS, single-configuration generator (Bash):

```bash
./build/banking-system
```

Windows, single-configuration generator (PowerShell):

```powershell
.\build\banking-system.exe
```

Windows, Visual Studio multi-configuration generator (PowerShell):

```powershell
.\build\Release\banking-system.exe
```

The interactive menu provides customer registration, account creation, deposits, withdrawals, transfers, account listing, recent account transactions, customer listing, customer search, and customer updates. Menu input is read from the terminal. Amounts must be positive and may have up to two decimal places.

## Run tests

Configure with testing enabled, build, and run CTest from the repository root.

Linux or WSL (Bash):

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Windows (PowerShell):

```powershell
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

The `banking-unit` test covers customer and account operations, persistence, backup recovery, and transaction-history validation, including transfer consistency. The `banking-customer-viewing-cli` test exercises customer listing, lookup, account display, customer updates, invalid IDs, and persistence across application runs. Tests use temporary data locations rather than the default repository database.

## Database and persistence

The application uses `bank-data.db` in its current working directory. Customer, account, and transaction records are stored as local text in the existing version-1 format. Money is represented internally as integer cents. Existing records are checked for structural and transaction-history consistency when loaded.

When saving, the application keeps a `.bak` backup of the previous main database. If the main database is missing or fails validation and a backup exists, the application validates and attempts to restore the backup. If both files are missing, it starts with empty data; invalid data without a valid backup is reported rather than silently cleared. The repository `.gitignore` excludes the default database and generated build directories.

## Limitations

- This is a local terminal simulator; it has no graphical interface, user authentication, or connection to banking services.
- The local text database is not encrypted and should not be treated as secure storage for real financial or personal data.
- Customer names and email addresses are checked for blank values, but email format and uniqueness are not validated.
- Accounts start at zero. The application does not support account closure, customer deletion, interest, or fees.
- The program does not provide multi-user coordination or concurrent database access.
- CMake install rules are not currently defined.

## Copyright

© 2026 Zoe-Shahid. All rights reserved. This repository is publicly viewable. No permission is granted to copy, modify, redistribute, or commercially reuse this work without prior written permission from Zoe-Shahid.
