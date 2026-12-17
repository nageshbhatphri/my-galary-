#pragma once

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

struct sqlite3;
struct sqlite3_stmt;

namespace fg {

class DbError : public std::runtime_error {
public:
    explicit DbError(const std::string& msg) : std::runtime_error(msg) {}
};

class Statement {
public:
    Statement(sqlite3* db, std::string_view sql);
    ~Statement();

    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;
    Statement(Statement&& other) noexcept;
    Statement& operator=(Statement&& other) noexcept;

    void bind(int index, int value);
    void bind(int index, int64_t value);
    void bind(int index, double value);
    void bind(int index, std::string_view value);
    void bindNull(int index);
    void bindOptionalDouble(int index, const std::optional<double>& value);

    bool step();
    void execute();
    void reset();

    int columnInt(int col) const;
    int64_t columnInt64(int col) const;
    double columnDouble(int col) const;
    std::optional<double> columnOptionalDouble(int col) const;
    std::string columnText(int col) const;
    bool columnIsNull(int col) const;

private:
    sqlite3* db_ = nullptr;
    sqlite3_stmt* stmt_ = nullptr;
};

class Database {
public:
    Database() = default;
    ~Database();

    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    void open(const std::filesystem::path& dbPath);
    void close();
    bool isOpen() const;

    void execute(std::string_view sql);
    Statement prepare(std::string_view sql);

    int64_t lastInsertRowId() const;
    int changes() const;
    std::string journalMode();

    std::recursive_mutex& mutex() { return mutex_; }
    sqlite3* rawHandle() const { return db_; }

private:
    sqlite3* db_ = nullptr;
    mutable std::recursive_mutex mutex_;
};

class Transaction {
public:
    explicit Transaction(Database& db);
    ~Transaction();

    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;

    void commit();
    void rollback();

private:
    Database& db_;
    std::unique_lock<std::recursive_mutex> lock_;
    bool active_ = true;
};

void runMigrations(Database& db);

} // namespace fg
