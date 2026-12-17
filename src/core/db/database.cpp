#include "fg/database.hpp"
#include "fg/logger.hpp"

#include <sqlite3.h>
#include <utility>

namespace fg {

Statement::Statement(sqlite3* db, std::string_view sql) : db_(db) {
    if (!db_) {
        throw DbError("Cannot prepare statement on closed database");
    }
    const int rc = sqlite3_prepare_v2(
        db_,
        sql.data(),
        static_cast<int>(sql.size()),
        &stmt_,
        nullptr
    );
    if (rc != SQLITE_OK) {
        throw DbError(std::string("sqlite3_prepare_v2 failed: ") + sqlite3_errmsg(db_));
    }
}

Statement::~Statement() {
    if (stmt_) {
        sqlite3_finalize(stmt_);
        stmt_ = nullptr;
    }
}

Statement::Statement(Statement&& other) noexcept
    : db_(other.db_), stmt_(other.stmt_) {
    other.db_ = nullptr;
    other.stmt_ = nullptr;
}

Statement& Statement::operator=(Statement&& other) noexcept {
    if (this != &other) {
        if (stmt_) {
            sqlite3_finalize(stmt_);
        }
        db_ = other.db_;
        stmt_ = other.stmt_;
        other.db_ = nullptr;
        other.stmt_ = nullptr;
    }
    return *this;
}

void Statement::bind(int index, int value) {
    const int rc = sqlite3_bind_int(stmt_, index, value);
    if (rc != SQLITE_OK) {
        throw DbError(std::string("bind int failed: ") + sqlite3_errmsg(db_));
    }
}

void Statement::bind(int index, int64_t value) {
    const int rc = sqlite3_bind_int64(stmt_, index, static_cast<sqlite3_int64>(value));
    if (rc != SQLITE_OK) {
        throw DbError(std::string("bind int64 failed: ") + sqlite3_errmsg(db_));
    }
}

void Statement::bind(int index, double value) {
    const int rc = sqlite3_bind_double(stmt_, index, value);
    if (rc != SQLITE_OK) {
        throw DbError(std::string("bind double failed: ") + sqlite3_errmsg(db_));
    }
}

void Statement::bind(int index, std::string_view value) {
    const int rc = sqlite3_bind_text(
        stmt_,
        index,
        value.empty() ? "" : value.data(),
        static_cast<int>(value.size()),
        SQLITE_TRANSIENT
    );
    if (rc != SQLITE_OK) {
        throw DbError(std::string("bind text failed: ") + sqlite3_errmsg(db_));
    }
}

void Statement::bindNull(int index) {
    const int rc = sqlite3_bind_null(stmt_, index);
    if (rc != SQLITE_OK) {
        throw DbError(std::string("bind null failed: ") + sqlite3_errmsg(db_));
    }
}

void Statement::bindOptionalDouble(int index, const std::optional<double>& value) {
    if (value.has_value()) {
        bind(index, *value);
    } else {
        bindNull(index);
    }
}

bool Statement::step() {
    const int rc = sqlite3_step(stmt_);
    if (rc == SQLITE_ROW) {
        return true;
    }
    if (rc == SQLITE_DONE) {
        return false;
    }
    throw DbError(std::string("sqlite3_step failed: ") + sqlite3_errmsg(db_));
}

void Statement::execute() {
    step();
}

void Statement::reset() {
    sqlite3_reset(stmt_);
    sqlite3_clear_bindings(stmt_);
}

int Statement::columnInt(int col) const {
    return sqlite3_column_int(stmt_, col);
}

int64_t Statement::columnInt64(int col) const {
    return static_cast<int64_t>(sqlite3_column_int64(stmt_, col));
}

double Statement::columnDouble(int col) const {
    return sqlite3_column_double(stmt_, col);
}

std::optional<double> Statement::columnOptionalDouble(int col) const {
    if (columnIsNull(col)) {
        return std::nullopt;
    }
    return columnDouble(col);
}

std::string Statement::columnText(int col) const {
    const unsigned char* txt = sqlite3_column_text(stmt_, col);
    if (!txt) {
        return {};
    }
    const int len = sqlite3_column_bytes(stmt_, col);
    return std::string(reinterpret_cast<const char*>(txt), static_cast<size_t>(len));
}

bool Statement::columnIsNull(int col) const {
    return sqlite3_column_type(stmt_, col) == SQLITE_NULL;
}

Database::~Database() {
    close();
}

void Database::open(const std::filesystem::path& dbPath) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    close();

    if (dbPath != ":memory:" && !dbPath.parent_path().empty()) {
        std::error_code ec;
        std::filesystem::create_directories(dbPath.parent_path(), ec);
    }

    const std::string utf8Path = dbPath.u8string().empty()
        ? dbPath.string()
        : std::string(reinterpret_cast<const char*>(dbPath.u8string().c_str()));

    const int rc = sqlite3_open_v2(
        utf8Path.c_str(),
        &db_,
        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
        nullptr
    );
    if (rc != SQLITE_OK) {
        std::string err = db_ ? sqlite3_errmsg(db_) : "unknown sqlite error";
        if (db_) {
            sqlite3_close(db_);
            db_ = nullptr;
        }
        throw DbError("Failed to open SQLite DB: " + err);
    }

    sqlite3_busy_timeout(db_, 5000);
    execute("PRAGMA journal_mode=WAL;");
    execute("PRAGMA synchronous=NORMAL;");
    execute("PRAGMA foreign_keys=ON;");
    execute("PRAGMA temp_store=MEMORY;");

    runMigrations(*this);
    FG_LOG_INFO("db", "Opened SQLite database in WAL mode: " + utf8Path);
}

void Database::close() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (db_) {
        sqlite3_close_v2(db_);
        db_ = nullptr;
    }
}

bool Database::isOpen() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return db_ != nullptr;
}

void Database::execute(std::string_view sql) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!db_) {
        throw DbError("Cannot execute SQL on closed database");
    }
    char* errMsg = nullptr;
    const std::string sqlCopy(sql);
    const int rc = sqlite3_exec(db_, sqlCopy.c_str(), nullptr, nullptr, &errMsg);
    if (rc != SQLITE_OK) {
        std::string msg = errMsg ? errMsg : sqlite3_errmsg(db_);
        if (errMsg) {
            sqlite3_free(errMsg);
        }
        throw DbError("sqlite3_exec failed: " + msg);
    }
}

Statement Database::prepare(std::string_view sql) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return Statement(db_, sql);
}

int64_t Database::lastInsertRowId() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return db_ ? static_cast<int64_t>(sqlite3_last_insert_rowid(db_)) : 0;
}

int Database::changes() const {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return db_ ? sqlite3_changes(db_) : 0;
}

std::string Database::journalMode() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto stmt = prepare("PRAGMA journal_mode;");
    if (stmt.step()) {
        return stmt.columnText(0);
    }
    return {};
}

Transaction::Transaction(Database& db)
    : db_(db), lock_(db.mutex()) {
    db_.execute("BEGIN IMMEDIATE;");
}

Transaction::~Transaction() {
    if (active_) {
        try {
            rollback();
        } catch (...) {
        }
    }
}

void Transaction::commit() {
    if (active_) {
        db_.execute("COMMIT;");
        active_ = false;
    }
}

void Transaction::rollback() {
    if (active_) {
        db_.execute("ROLLBACK;");
        active_ = false;
    }
}

} // namespace fg
