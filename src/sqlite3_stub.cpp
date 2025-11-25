/* Minimal sqlite3 stub implementation - memory-only database */

#include "stdafx.h"
#include "sqlite3.h"
#include <vector>
#include <map>
#include <string>
#include <cstdlib>

struct sqlite3
{
	std::map<std::string, std::vector<std::vector<std::string>>> tables;
	std::string lastError;
};

struct sqlite3_stmt
{
	std::vector<std::vector<std::string>> results;
	size_t currentRow;
	size_t columnCount;
	
	sqlite3_stmt() : currentRow(0), columnCount(0) {}
};

int sqlite3_open(const char* filename, sqlite3** ppDb)
{
	*ppDb = new sqlite3();
	return SQLITE_OK;
}

int sqlite3_close(sqlite3* db)
{
	if (db)
		delete db;
	return SQLITE_OK;
}

int sqlite3_exec(sqlite3* db, const char* sql, int (*callback)(void*,int,char**,char**), void* arg, char** errmsg)
{
	// Simplified: just return OK without actually executing
	if (errmsg) *errmsg = NULL;
	return SQLITE_OK;
}

int sqlite3_prepare_v2(sqlite3* db, const char* zSql, int nByte, sqlite3_stmt** ppStmt, const char** pzTail)
{
	*ppStmt = new sqlite3_stmt();
	if (pzTail) *pzTail = zSql + (nByte < 0 ? strlen(zSql) : nByte);
	return SQLITE_OK;
}

int sqlite3_step(sqlite3_stmt* pStmt)
{
	if (!pStmt) return SQLITE_DONE;
	
	if (pStmt->currentRow < pStmt->results.size())
	{
		return SQLITE_ROW;
	}
	return SQLITE_DONE;
}

const char* sqlite3_column_text(sqlite3_stmt* pStmt, int iCol)
{
	if (!pStmt || pStmt->currentRow >= pStmt->results.size() || 
		iCol < 0 || iCol >= (int)pStmt->results[pStmt->currentRow].size())
		return "";
	
	return pStmt->results[pStmt->currentRow][iCol].c_str();
}

int sqlite3_column_int(sqlite3_stmt* pStmt, int iCol)
{
	const char* text = sqlite3_column_text(pStmt, iCol);
	return atoi(text);
}

double sqlite3_column_double(sqlite3_stmt* pStmt, int iCol)
{
	const char* text = sqlite3_column_text(pStmt, iCol);
	return atof(text);
}

int sqlite3_finalize(sqlite3_stmt* pStmt)
{
	if (pStmt)
		delete pStmt;
	return SQLITE_OK;
}

const char* sqlite3_errmsg(sqlite3* db)
{
	if (!db) return "Database is NULL";
	return db->lastError.c_str();
}
