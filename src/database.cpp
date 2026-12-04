#include "database.hpp"
#include <sqlite3.h>
#include <limits>

namespace payment_gateway {

Database::Database(const std::string& filename) {
    // TODO: sqlite3_open_v2(), busy_timeout, connection failure cleanup.
    // A connection must belong to one worker. Initialize WAL once for file DB.
   
    int rc = sqlite3_open_v2(filename.c_str(), &db_, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);

    if (rc != SQLITE_OK) {
        std::string error = db_ ? sqlite3_errmsg(db_) : "open failed";
        if (db_) sqlite3_close(db_);
        throw DatabaseError(error);
        }

        rc=sqlite3_busy_timeout(db_, 5000);
     if (rc != SQLITE_OK) {
        sqlite3_close(db_);
        throw DatabaseError("Busy timeout setup failed");
    }
    rc = sqlite3_exec(db_,"PRAGMA foreign_keys = ON;",nullptr,nullptr,nullptr);

    if (rc != SQLITE_OK) {
        sqlite3_close(db_);
        throw DatabaseError("Foreign keys setup failed");
    }
// Finish all statements before sqlite3_close(db).
 
}
Database::~Database() noexcept {
    // TODO: close the owned connection; ensure all statements finalized first.
    if (db_) {
         sqlite3_close(db_); 
    }
}
Statement Database::prepare(const std::string& sql) {
    // TODO: sqlite3_prepare_v2; reject trailing SQL beyond one statement.
     sqlite3_stmt* st = nullptr;
    const char* tail = nullptr;

    int rc = sqlite3_prepare_v2(
        db_, sql.c_str(), -1, &st, &tail
    );

    if (rc != SQLITE_OK) {
        throw DatabaseError(sqlite3_errmsg(db_));
    }

    Statement stmt{st};

    if (!st) {
        throw DatabaseError("Empty SQL statement");
    }

    while (tail && *tail &&
           std::isspace(static_cast<unsigned char>(*tail))) {
        ++tail;
    }

    if (tail && *tail != '\0') {
        throw DatabaseError("Trailing SQL is not allowed");
    }

    return stmt;

}
void Database::execute_trusted(const std::string& sql) {
    // TODO: sqlite3_exec; for fixed, application-controlled SQL only.
    char* error = nullptr;
    int rc = sqlite3_exec(db_, sql.c_str(),
    nullptr, nullptr, &error);
    if (rc != SQLITE_OK) {
    std::string msg = error ? error : sqlite3_errmsg(db_);
    sqlite3_free(error);
    throw DatabaseError(msg);
    }

}
Transaction Database::begin_transaction() {
    // TODO: BEGIN IMMEDIATE; construct a rollback-on-destruction guard.
    execute_trusted("BEGIN IMMEDIATE");
    return Transaction{*this};
}
std::int64_t Database::last_insert_id() const {
    // TODO: sqlite3_last_insert_rowid.
   return sqlite3_last_insert_rowid(db_);

}
int Database::changes() const {
    // TODO: sqlite3_changes.
    return sqlite3_changes(db_);
}

Statement::Statement(sqlite3_stmt* statement) noexcept : statement_(statement) {}
Statement::~Statement() noexcept {
    // TODO: sqlite3_finalize(statement_). Must not throw.
    sqlite3_finalize(statement_);
}
Statement::Statement(Statement&& other) noexcept : statement_(other.statement_) {
    other.statement_ = nullptr;
}
Statement& Statement::operator=(Statement&& other) noexcept {
    // TODO: finalize currently owned statement before taking other's pointer.
    if (this != &other) { 
        sqlite3_finalize(statement_);
        statement_ = other.statement_; 
        other.statement_ = nullptr; 
    }
    
    return *this;
}
void Statement::bind(int index, std::int64_t value) {
    // TODO: sqlite3_bind_int64; validate index and return code.
     if (index < 1 || index > sqlite3_bind_parameter_count(statement_)) {
        throw std::out_of_range("Invalid parameter index");
    }

    int rc = sqlite3_bind_int64(statement_, index, value);

    if (rc != SQLITE_OK) {
        throw std::runtime_error("Bind int64 failed");
    }
}
void Statement::bind(int index, std::string_view value) {
    // TODO: sqlite3_bind_text(..., SQLITE_TRANSIENT), length check.
        if (value.size() > std::numeric_limits<int>::max()) {
            throw std::length_error("String too long");
        }

    int rc = sqlite3_bind_text( statement_,index,value.empty() ? "" : value.data(),static_cast<int>(value.size()),SQLITE_TRANSIENT);

    if (rc != SQLITE_OK) {
        throw std::runtime_error("Bind text failed");
    }
}
void Statement::bind_null(int index) {
     // TODO: sqlite3_bind_null.
    int rc = sqlite3_bind_null(statement_, index);

    if (rc != SQLITE_OK) {
        throw DatabaseError("Bind null failed");
    }
}
void Statement::bind(std::string_view name, std::int64_t value) {
    // TODO: sqlite3_bind_parameter_index; reuse typed positional overload.
    std::string param_name(name);

    int index = sqlite3_bind_parameter_index(statement_,param_name.c_str());
    if (index == 0) {
        throw std::out_of_range("Parameter name not found");
    }
    bind(index, value);
   
}
void Statement::bind(std::string_view name, std::string_view value) {
    // TODO: sqlite3_bind_parameter_index; reuse typed positional overload.
      std::string param_name(name);
    int index = sqlite3_bind_parameter_index(statement_,param_name.c_str());
    if (index == 0) {
        throw std::out_of_range("Parameter name not found");
    }
    bind(index, value);
}
bool Statement::step() {
    // TODO: sqlite3_step: SQLITE_ROW/SQLITE_DONE/errors.
       int rc = sqlite3_step(statement_);

    if (rc == SQLITE_ROW) {
        return true;
    }

    if (rc == SQLITE_DONE) {
        return false;
    }

    throw std::runtime_error(
        sqlite3_errmsg(sqlite3_db_handle(statement_))
    );
}
std::int64_t Statement::column_int64(int column) const {
    return sqlite3_column_int64(statement_,column);
}
std::string Statement::column_text(int column) const {

    auto text = sqlite3_column_text(statement_, column);
    if (!text) return std::string{};
    
    return std::string(
        reinterpret_cast<const char*>(text),
        sqlite3_column_bytes(statement_, column)
    );
}
bool Statement::column_is_null(int column) const {
 
    return sqlite3_column_type(statement_, column) == SQLITE_NULL;
}
void Statement::reset() {
    // TODO: sqlite3_reset + sqlite3_clear_bindings; check errors.
    int reset_rc = sqlite3_reset(statement_);
    int clear_rc = sqlite3_clear_bindings(statement_);

    if (reset_rc != SQLITE_OK) {
        throw DatabaseError("Statement reset failed");
    }

    if (clear_rc != SQLITE_OK) {
        throw DatabaseError("Clear bindings failed");
    }
}

Transaction::Transaction(Database& database) : database_(&database), active_(true) {}
Transaction::~Transaction() noexcept {
    // TODO: ROLLBACK if active_ (must not throw; log safely if necessary).
    try{
        rollback();
    }
    catch(...)
    {

    }
        
}


Transaction::Transaction(Transaction&& other) noexcept
    : database_(other.database_), active_(other.active_) {
    other.database_ = nullptr; other.active_ = false;
}
Transaction& Transaction::operator=(Transaction&& other) noexcept {
    // TODO: rollback own active transaction before taking ownership.
    if (this != &other) {
        try {
                rollback();
            }
            catch (...) {
                // Handle rollback failure without throwing.
            }
        
        database_ = other.database_; 
        active_ = other.active_;

        other.database_ = nullptr; 
        other.active_ = false;
    }

    return *this;
}
void Transaction::commit() {
    // TODO: COMMIT; mark inactive only after successful commit.
       if (active_ && database_) {
        database_->execute_trusted("COMMIT");
        active_ = false;
    }
}
void Transaction::rollback() {
    // TODO: ROLLBACK; mark inactive after successful rollback.
    if (active_ && database_) {
        database_->execute_trusted("ROLLBACK");
        active_ = false;
    }
}

} // namespace payment_gateway
