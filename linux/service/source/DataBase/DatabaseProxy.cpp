//
// Created by luocf on 2019/6/12.
//

#include "DatabaseProxy.h"
#include <algorithm>
#include <cstring>
#include <map>
#include <iostream>
#include <../../common/Log.hpp>

namespace chatrobot {
    DatabaseProxy::DatabaseProxy() {
        mMessageList = std::make_shared<std::vector<std::shared_ptr<MessageInfo>>>();
        mMemberList = std::make_shared<std::vector<std::shared_ptr<MemberInfo>>>();
        mBlockMemberList = std::make_shared<std::vector<std::shared_ptr<MemberInfo>>>();
        mRemovedMemberList = std::make_shared<std::vector<std::shared_ptr<MemberInfo>>>();
        mAgentMap = std::make_shared<std::map<std::string, std::string>>();
        mSignerList = std::make_shared<std::vector<std::string>>();
    }

    DatabaseProxy::~DatabaseProxy() {
        mMemberList.reset();
        mMessageList.reset();
        mBlockMemberList.reset();
        mRemovedMemberList.reset();
        mAgentMap.reset();
        mSignerList.reset();
    }

    void DatabaseProxy::updateMemberInfo(std::shared_ptr<std::string> friendid,
                                         std::shared_ptr<std::string> nickname,
                                         int status,
                                         std::time_t time_stamp) {
        std::shared_ptr<MemberInfo> member_info = this->getMemberInfo(friendid);
        MUTEX_LOCKER locker_sync_data(_SyncedMemberList);
        std::shared_ptr<std::string> tmp_nickname = nickname;
        sqlite3_stmt *stmt = nullptr;
        int rv;
        // Bound parameters: names are chosen by members, and one with an apostrophe made
        // the old string-built SQL fail ("near s"), leaving the DB behind memory.
        if (member_info.get() != nullptr) {
            member_info->Lock();
            if (!tmp_nickname->empty()) {
                member_info->mNickName = tmp_nickname;
            } else {
                tmp_nickname = member_info->mNickName;
            }
            if (time_stamp > member_info->mMsgTimeStamp) {
                member_info->mMsgTimeStamp = time_stamp;
            }
            member_info->mStatus = status;
            const std::string nick = *tmp_nickname;
            const int st = member_info->mStatus;
            const sqlite3_int64 ts = static_cast<sqlite3_int64>(member_info->mMsgTimeStamp);
            const std::string fid = *member_info->mFriendid;
            member_info->UnLock();
            rv = sqlite3_prepare_v2(mDb, "UPDATE member_table SET NickName=?, Status=?, MsgTimeStamp=? WHERE Friendid=?;",
                                    -1, &stmt, nullptr);
            if (rv == SQLITE_OK) {
                sqlite3_bind_text(stmt, 1, nick.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_int(stmt, 2, st);
                sqlite3_bind_int64(stmt, 3, ts);
                sqlite3_bind_text(stmt, 4, fid.c_str(), -1, SQLITE_TRANSIENT);
            }
        } else {
            member_info = std::make_shared<chatrobot::MemberInfo>(
                    friendid, nickname, status, time_stamp);
            mMemberList->push_back(member_info);
            rv = sqlite3_prepare_v2(mDb, "INSERT INTO member_table VALUES(NULL,?,?,?,0);", -1, &stmt, nullptr);
            if (rv == SQLITE_OK) {
                sqlite3_bind_text(stmt, 1, member_info->mFriendid->c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 2, member_info->mNickName->c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_int(stmt, 3, member_info->mStatus);
            }
        }
        if (rv == SQLITE_OK) {
            rv = sqlite3_step(stmt);
            if (rv != SQLITE_DONE) {
                Log::I(DatabaseProxy::TAG, "SQLite updateMemberInfo error: %s\n", sqlite3_errmsg(mDb));
            }
        } else {
            Log::I(DatabaseProxy::TAG, "SQLite updateMemberInfo prepare error: %s\n", sqlite3_errmsg(mDb));
        }
        sqlite3_finalize(stmt);
    }

    std::shared_ptr<MemberInfo>
    DatabaseProxy::getMemberInfo(std::shared_ptr<std::string> friendid) {
        MUTEX_LOCKER locker_sync_data(_SyncedMemberList);
        for (int i = 0; i < mMemberList->size(); i++) {
            std::shared_ptr<MemberInfo> member_info = mMemberList->at(i);
            if (member_info.get() == nullptr) {
                continue;
            }
            member_info->Lock();
            if (member_info->mFriendid->compare(*friendid.get()) == 0) {
                member_info->UnLock();
                return member_info;
            }
            member_info->UnLock();
        }
        return std::shared_ptr<MemberInfo>(nullptr);
    }

    std::shared_ptr<MemberInfo> DatabaseProxy::getMemberInfo(int index) {
        MUTEX_LOCKER locker_sync_data(_SyncedMemberList);
        for (int i = 0; i < mMemberList->size(); i++) {
            std::shared_ptr<MemberInfo> member_info = mMemberList->at(i);
            if (member_info.get() == nullptr) {
                continue;
            }
            member_info->Lock();
            if (member_info->mIndex == index) {
                member_info->UnLock();
                return member_info;
            }
            member_info->UnLock();
        }
        return std::shared_ptr<MemberInfo>(nullptr);
    }
    bool DatabaseProxy::deleteRemovedListMember(std::string friendid) {
        MUTEX_LOCKER locker_sync_data(_SyncedMemberList);
        for (int i = 0; i < mRemovedMemberList->size(); i++) {
            std::shared_ptr<MemberInfo> member_info = mRemovedMemberList->at(i);
            if (member_info.get() == nullptr) {
                continue;
            }
            member_info->Lock();
            if(member_info->mFriendid->compare(friendid) == 0) {
                mRemovedMemberList->push_back(member_info);
                mRemovedMemberList->erase(std::begin(*mRemovedMemberList.get()) + i);
                member_info->UnLock();
                return true;
            }
            member_info->UnLock();
        }
        return false;
    }

    std::shared_ptr<MemberInfo>
    DatabaseProxy::getBlockMemberInfo(std::shared_ptr<std::string> friendid) {
        MUTEX_LOCKER locker_sync_data(_SyncedBlockMemberList);
        for (int i = 0; i < mBlockMemberList->size(); i++) {
            std::shared_ptr<MemberInfo> member_info = mBlockMemberList->at(i);
            if (member_info.get() == nullptr) {
                continue;
            }
            member_info->Lock();
            if (member_info->mFriendid->compare(*friendid.get()) == 0) {
                member_info->UnLock();
                return member_info;
            }
            member_info->UnLock();
        }
        return std::shared_ptr<MemberInfo>(nullptr);
    }
    std::shared_ptr<MemberInfo> DatabaseProxy::getBlockMemberInfo(int index) {
        MUTEX_LOCKER locker_sync_data(_SyncedBlockMemberList);
        for (int i = 0; i < mBlockMemberList->size(); i++) {
            std::shared_ptr<MemberInfo> member_info = mBlockMemberList->at(i);
            if (member_info.get() == nullptr) {
                continue;
            }
            member_info->Lock();
            if (member_info->mIndex == index) {
                member_info->UnLock();
                return member_info;
            }
            member_info->UnLock();
        }
        return std::shared_ptr<MemberInfo>(nullptr);
    }
    std::shared_ptr<std::string> DatabaseProxy::getGroupNickName() {
        return mNickName;
    }

    void DatabaseProxy::updateGroupNickName(std::shared_ptr<std::string> nick_name) {
        MUTEX_LOCKER locker_sync_data(_SyncedGroupInfo);
        const char *sql = mNickName.get() == nullptr
                          ? "insert into group_info_table values(NULL, ?);"
                          : "update group_info_table set NickName=? where id=1;";
        sqlite3_stmt *stmt = nullptr;
        if (sqlite3_prepare_v2(mDb, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            Log::I(TAG, "SQLite updateGroupNickName prepare error: %s\n", sqlite3_errmsg(mDb));
            return;
        }
        sqlite3_bind_text(stmt, 1, nick_name->c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) != SQLITE_DONE) {
            Log::I(TAG, "SQLite update updateGroupNickName error: %s\n", sqlite3_errmsg(mDb));
        }
        sqlite3_finalize(stmt);
        mNickName = nick_name;
    }

    void DatabaseProxy::addMessgae(std::shared_ptr<std::string> friend_id,
                                   std::string message, std::time_t send_time,
                                   std::time_t post_time) {
        MUTEX_LOCKER locker_sync_data(_SyncedMessageList);
        if (friend_id.get() == nullptr) {
            Log::I(DatabaseProxy::TAG, "SQLite addMessgae error: friend_id is null");
            return;
        }

        const char *sql = "insert into message_table (Friendid, Msg, SendTimeStamp, PostTimeStamp)"
                          " values(?, ?, ?, ?);";
        sqlite3_stmt *stmt = nullptr;
        int rv = sqlite3_prepare_v2(mDb, sql, -1, &stmt, nullptr);
        if (rv != SQLITE_OK) {
            Log::I(DatabaseProxy::TAG, "SQLite addMessgae prepare error: %s\n", sqlite3_errmsg(mDb));
            return;
        }

        sqlite3_bind_text(stmt, 1, friend_id->c_str(), -1, SQLITE_TRANSIENT);
        // Exactly message.size() bytes. A payload with a 0x00 in it (a file
        // message) is stored as a BLOB: TEXT with -1 stopped at the first NUL.
        if (message.find('\0') == std::string::npos) {
            sqlite3_bind_text(stmt, 2, message.data(), static_cast<int>(message.size()), SQLITE_TRANSIENT);
        } else {
            sqlite3_bind_blob(stmt, 2, message.data(), static_cast<int>(message.size()), SQLITE_TRANSIENT);
        }
        sqlite3_bind_int64(stmt, 3, static_cast<sqlite3_int64>(send_time));
        if (post_time > 0) {
            sqlite3_bind_int64(stmt, 4, static_cast<sqlite3_int64>(post_time));
        } else {
            sqlite3_bind_null(stmt, 4);
        }

        rv = sqlite3_step(stmt);
        if (rv != SQLITE_DONE) {
            Log::I(DatabaseProxy::TAG, "SQLite addMessgae step error: %s\n", sqlite3_errmsg(mDb));
        }
        sqlite3_finalize(stmt);
    }
    std::shared_ptr<std::vector<std::shared_ptr<MessageInfo>>>
    DatabaseProxy::getMessages(std::shared_ptr<std::string> friend_id, std::time_t send_time, int max_limit) {
        MUTEX_LOCKER locker_sync_data(_SyncedMessageList);
        // Newest max_limit messages not from friend_id after send_time, returned
        // oldest first. Read as bytes (column_blob/bytes), never as C strings,
        // so file messages come back whole. kMaxBytes bounds one replay: once
        // the newer messages fill it, older ones are left out, as messages
        // past max_limit always were.
        static const size_t kMaxBytes = 64u * 1024u * 1024u;
        const char *sql = "select FriendId, Msg, SendTimeStamp, PostTimeStamp from message_table"
                          " where FriendId!=? and SendTimeStamp>?"
                          " order by SendTimeStamp desc limit ?;";
        sqlite3_stmt *pStmt = nullptr;
        if (sqlite3_prepare_v2(mDb, sql, -1, &pStmt, nullptr) != SQLITE_OK) {
            Log::I(TAG, "getMessages prepare error: %s", sqlite3_errmsg(mDb));
            return std::shared_ptr<std::vector<std::shared_ptr<MessageInfo>>>(nullptr);
        }
        sqlite3_bind_text(pStmt, 1, friend_id->data(), static_cast<int>(friend_id->size()), SQLITE_TRANSIENT);
        sqlite3_bind_int64(pStmt, 2, static_cast<sqlite3_int64>(send_time));
        sqlite3_bind_int(pStmt, 3, max_limit);

        std::shared_ptr<std::vector<std::shared_ptr<MessageInfo>>> messages_list = std::make_shared<std::vector<std::shared_ptr<MessageInfo>>>();
        size_t total = 0;
        int rc;
        while ((rc = sqlite3_step(pStmt)) == SQLITE_ROW) {
            const unsigned char *fid = sqlite3_column_text(pStmt, 0);
            const void *msg = sqlite3_column_blob(pStmt, 1);
            const int msg_len = sqlite3_column_bytes(pStmt, 1);
            if (!messages_list->empty() && total + static_cast<size_t>(msg_len) > kMaxBytes) {
                break;
            }
            total += static_cast<size_t>(msg_len);
            std::shared_ptr<MessageInfo> message_info = std::make_shared<MessageInfo>();
            message_info->mFriendid = std::make_shared<std::string>(fid != nullptr ? (const char *) fid : "");
            message_info->mMsg = std::make_shared<std::string>(
                    msg != nullptr ? std::string(static_cast<const char *>(msg), msg_len) : std::string());
            message_info->mSendTimeStamp = static_cast<std::time_t>(sqlite3_column_int64(pStmt, 2));
            message_info->mPostTimeStamp = static_cast<std::time_t>(sqlite3_column_int64(pStmt, 3));
            messages_list->push_back(message_info);
        }
        if (rc != SQLITE_ROW && rc != SQLITE_DONE) {
            Log::I(TAG, "getMessages step error: %s", sqlite3_errmsg(mDb));
        }
        sqlite3_finalize(pStmt);
        std::reverse(messages_list->begin(), messages_list->end());
        return messages_list;
    }

    void DatabaseProxy::setBlockName(const std::string &friendid, const std::string &name) {
        MUTEX_LOCKER locker_sync_data(_SyncedSignerList);
        sqlite3_stmt *stmt = nullptr;
        if (sqlite3_prepare_v2(mDb, "INSERT OR REPLACE INTO block_name_table(Friendid, NickName) VALUES(?,?);",
                               -1, &stmt, nullptr) != SQLITE_OK) {
            return;
        }
        sqlite3_bind_text(stmt, 1, friendid.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, name.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }

    std::string DatabaseProxy::getBlockName(const std::string &friendid) {
        MUTEX_LOCKER locker_sync_data(_SyncedSignerList);
        sqlite3_stmt *stmt = nullptr;
        std::string name;
        if (sqlite3_prepare_v2(mDb, "SELECT NickName FROM block_name_table WHERE Friendid=?;", -1, &stmt,
                               nullptr) != SQLITE_OK) {
            return name;
        }
        sqlite3_bind_text(stmt, 1, friendid.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            const unsigned char *v = sqlite3_column_text(stmt, 0);
            if (v) name = reinterpret_cast<const char *>(v);
        }
        sqlite3_finalize(stmt);
        return name;
    }

    std::vector<std::shared_ptr<MemberInfo>> DatabaseProxy::getBlockMemberListCopy() {
        MUTEX_LOCKER locker_sync_data(_SyncedBlockMemberList);
        return *mBlockMemberList;
    }

    std::shared_ptr<std::vector<std::shared_ptr<MemberInfo>>> DatabaseProxy::getFriendList() {
        MUTEX_LOCKER locker_sync_data(_SyncedMemberList);
        return mMemberList;
    }
    bool DatabaseProxy::inRemovedList(std::string friendid) {
        MUTEX_LOCKER locker_sync_data(_SyncedMemberList);
        for (int i = 0; i < mRemovedMemberList->size(); i++) {
            std::shared_ptr<MemberInfo> member_info = mRemovedMemberList->at(i);
            if (member_info.get() == nullptr) {
                continue;
            }
            member_info->Lock();
            if(member_info->mFriendid->compare(friendid) == 0) {
                member_info->UnLock();
                return true;
            }
            member_info->UnLock();
        }

        Log::I(TAG, "inRemovedList not exist, friendid:%s", friendid.c_str());
        return false;
    }
    bool DatabaseProxy::removeMember(std::string friendid) {
        MUTEX_LOCKER locker_sync_data(_SyncedMemberList);
        for (int i = 0; i < mMemberList->size(); i++) {
            std::shared_ptr<MemberInfo> member_info = mMemberList->at(i);
            if (member_info.get() == nullptr) {
                continue;
            }
            member_info->Lock();
            if(member_info->mFriendid->compare(friendid) == 0) {
                mRemovedMemberList->push_back(member_info);
                mMemberList->erase(std::begin(*mMemberList.get()) + i);
                char *errMsg = NULL;
                std::string t_strSql;
                t_strSql = "delete from member_table where FriendId='" + friendid + "';";
                //消息直接入库
                int rv = sqlite3_exec(mDb, t_strSql.c_str(), callback, this, &errMsg);
                if (rv != SQLITE_OK) {
                    Log::I(DatabaseProxy::TAG, "SQLite removeMember error: %s\n",
                           errMsg);
                }
                member_info->UnLock();
                return true;
            }
            member_info->UnLock();
        }
        Log::I(TAG, "removeMember not exist, friendid:%s", friendid.c_str());
        return false;
    }

    void DatabaseProxy::addBlockMember(std::shared_ptr<MemberInfo> memberinfo){
        MUTEX_LOCKER locker_sync_data(_SyncedBlockMemberList);
        std::string t_strSql = "";
        char *errMsg = NULL;
        mBlockMemberList->push_back(memberinfo);
        t_strSql = "insert into block_member_table values(NULL,'"+*memberinfo->mFriendid.get()+"');";

        //消息直接入库
        int rv = sqlite3_exec(mDb, t_strSql.c_str(), callback, this, &errMsg);
        if (rv != SQLITE_OK) {
            Log::I(DatabaseProxy::TAG, "SQLite update addBlockMember error: %s\n",
                   errMsg);
        }
    }

    bool DatabaseProxy::removeBlockMember(std::string friendid) {
        MUTEX_LOCKER locker_sync_data(_SyncedBlockMemberList);
        for (int i = 0; i < mBlockMemberList->size(); i++) {
            std::shared_ptr<MemberInfo> member_info = mBlockMemberList->at(i);
            if (member_info.get() == nullptr) {
                continue;
            }
            member_info->Lock();
            if(member_info->mFriendid->compare(friendid) == 0) {
                mBlockMemberList->erase(std::begin(*mBlockMemberList.get()) + i);
                char *errMsg = NULL;
                std::string t_strSql;
                t_strSql = "delete from block_member_table where FriendId='" + friendid + "';";
                //消息直接入库
                int rv = sqlite3_exec(mDb, t_strSql.c_str(), callback, this, &errMsg);
                if (rv != SQLITE_OK) {
                    Log::I(DatabaseProxy::TAG, "SQLite removeBlockMember error: %s\n",
                           errMsg);
                }
                member_info->UnLock();
                return true;
            }
            member_info->UnLock();
        }
        Log::I(TAG, "removeBlockMember not exist, friendid:%s", friendid.c_str());
        return false;
    }

    bool DatabaseProxy::addAgent(const std::string &user_id, const std::string &address) {
        MUTEX_LOCKER locker_sync_data(_SyncedAgentList);
        if (user_id.empty() || address.empty()) {
            return false;
        }
        std::string t_strSql = "";
        char *errMsg = NULL;
        t_strSql = "INSERT OR REPLACE INTO agent_table(UserId, Address) VALUES('"
                   + user_id + "','" + address + "');";
        int rv = sqlite3_exec(mDb, t_strSql.c_str(), callback, this, &errMsg);
        if (rv != SQLITE_OK) {
            Log::I(DatabaseProxy::TAG, "SQLite addAgent error: %s\n", errMsg);
            return false;
        }
        (*mAgentMap.get())[user_id] = address;
        return true;
    }

    bool DatabaseProxy::removeAgent(const std::string &user_id) {
        MUTEX_LOCKER locker_sync_data(_SyncedAgentList);
        if (user_id.empty()) {
            return false;
        }
        std::string t_strSql = "";
        char *errMsg = NULL;
        t_strSql = "delete from agent_table where UserId='" + user_id + "';";
        int rv = sqlite3_exec(mDb, t_strSql.c_str(), callback, this, &errMsg);
        if (rv != SQLITE_OK) {
            Log::I(DatabaseProxy::TAG, "SQLite removeAgent error: %s\n", errMsg);
            return false;
        }
        mAgentMap->erase(user_id);
        return true;
    }

    bool DatabaseProxy::hasAgent(const std::string &user_id) {
        MUTEX_LOCKER locker_sync_data(_SyncedAgentList);
        return mAgentMap->find(user_id) != mAgentMap->end();
    }

    std::shared_ptr<std::string> DatabaseProxy::getAgentAddress(const std::string &user_id) {
        MUTEX_LOCKER locker_sync_data(_SyncedAgentList);
        auto it = mAgentMap->find(user_id);
        if (it == mAgentMap->end()) {
            return std::shared_ptr<std::string>(nullptr);
        }
        return std::make_shared<std::string>(it->second);
    }

    std::shared_ptr<std::vector<std::shared_ptr<std::string>>> DatabaseProxy::getAgentUserIdList() {
        MUTEX_LOCKER locker_sync_data(_SyncedAgentList);
        auto result = std::make_shared<std::vector<std::shared_ptr<std::string>>>();
        for (const auto &item : *mAgentMap.get()) {
            result->push_back(std::make_shared<std::string>(item.first));
        }
        return result;
    }
    // Signers may edit this group's beagles.eth record. The list is what the
    // group key signs, so it is stored with bound parameters: a userid with a
    // quote in it would otherwise rewrite the statement.
    bool DatabaseProxy::addSigner(const std::string &user_id) {
        MUTEX_LOCKER locker_sync_data(_SyncedSignerList);
        if (user_id.empty()) {
            return false;
        }
        if (std::find(mSignerList->begin(), mSignerList->end(), user_id) != mSignerList->end()) {
            return true;
        }
        const char *sql = "INSERT OR IGNORE INTO signer_table(UserId, AddedAt) VALUES(?,?);";
        sqlite3_stmt *stmt = nullptr;
        if (sqlite3_prepare_v2(mDb, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            Log::I(DatabaseProxy::TAG, "SQLite addSigner prepare error: %s", sqlite3_errmsg(mDb));
            return false;
        }
        sqlite3_bind_text(stmt, 1, user_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt, 2, static_cast<sqlite3_int64>(std::time(nullptr)));
        int rv = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        if (rv != SQLITE_DONE) {
            Log::I(DatabaseProxy::TAG, "SQLite addSigner error: %s", sqlite3_errmsg(mDb));
            return false;
        }
        mSignerList->push_back(user_id);
        return true;
    }

    bool DatabaseProxy::removeSigner(const std::string &user_id) {
        MUTEX_LOCKER locker_sync_data(_SyncedSignerList);
        if (user_id.empty()) {
            return false;
        }
        const char *sql = "DELETE FROM signer_table WHERE UserId=?;";
        sqlite3_stmt *stmt = nullptr;
        if (sqlite3_prepare_v2(mDb, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            Log::I(DatabaseProxy::TAG, "SQLite removeSigner prepare error: %s", sqlite3_errmsg(mDb));
            return false;
        }
        sqlite3_bind_text(stmt, 1, user_id.c_str(), -1, SQLITE_TRANSIENT);
        int rv = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        if (rv != SQLITE_DONE) {
            Log::I(DatabaseProxy::TAG, "SQLite removeSigner error: %s", sqlite3_errmsg(mDb));
            return false;
        }
        mSignerList->erase(std::remove(mSignerList->begin(), mSignerList->end(), user_id),
                           mSignerList->end());
        return true;
    }

    bool DatabaseProxy::hasSigner(const std::string &user_id) {
        MUTEX_LOCKER locker_sync_data(_SyncedSignerList);
        return std::find(mSignerList->begin(), mSignerList->end(), user_id) != mSignerList->end();
    }

    std::shared_ptr<std::vector<std::shared_ptr<std::string>>> DatabaseProxy::getSignerUserIdList() {
        MUTEX_LOCKER locker_sync_data(_SyncedSignerList);
        auto result = std::make_shared<std::vector<std::shared_ptr<std::string>>>();
        for (const auto &user_id : *mSignerList.get()) {
            result->push_back(std::make_shared<std::string>(user_id));
        }
        return result;
    }

    bool DatabaseProxy::setSignerProof(const std::string &signers, const std::string &proof,
                                       std::time_t signed_at) {
        MUTEX_LOCKER locker_sync_data(_SyncedSignerList);
        const char *sql = "INSERT OR REPLACE INTO signer_proof_table(id, Signers, Proof, SignedAt) VALUES(1,?,?,?);";
        sqlite3_stmt *stmt = nullptr;
        if (sqlite3_prepare_v2(mDb, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            Log::I(DatabaseProxy::TAG, "SQLite setSignerProof prepare error: %s", sqlite3_errmsg(mDb));
            return false;
        }
        sqlite3_bind_text(stmt, 1, signers.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, proof.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt, 3, static_cast<sqlite3_int64>(signed_at));
        int rv = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        if (rv != SQLITE_DONE) {
            Log::I(DatabaseProxy::TAG, "SQLite setSignerProof error: %s", sqlite3_errmsg(mDb));
            return false;
        }
        return true;
    }

    bool DatabaseProxy::getSignerProof(std::string &signers, std::string &proof) {
        MUTEX_LOCKER locker_sync_data(_SyncedSignerList);
        const char *sql = "SELECT Signers, Proof FROM signer_proof_table WHERE id=1;";
        sqlite3_stmt *stmt = nullptr;
        if (sqlite3_prepare_v2(mDb, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            return false;
        }
        bool found = false;
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            const unsigned char *s = sqlite3_column_text(stmt, 0);
            const unsigned char *p = sqlite3_column_text(stmt, 1);
            signers = s ? reinterpret_cast<const char *>(s) : "";
            proof = p ? reinterpret_cast<const char *>(p) : "";
            found = true;
        }
        sqlite3_finalize(stmt);
        return found;
    }

    bool DatabaseProxy::addFloodMute(const std::string &user_id, int64_t muted_at_ms,
                                     int64_t muted_until_ms) {
        MUTEX_LOCKER locker_sync_data(_SyncedBlockMemberList);
        const char *sql = "INSERT INTO flood_mute_table(Friendid, MutedAt, MutedUntil) VALUES(?,?,?);";
        sqlite3_stmt *stmt = nullptr;
        if (sqlite3_prepare_v2(mDb, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            Log::I(TAG, "SQLite addFloodMute prepare error: %s", sqlite3_errmsg(mDb));
            return false;
        }
        sqlite3_bind_text(stmt, 1, user_id.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt, 2, muted_at_ms);
        sqlite3_bind_int64(stmt, 3, muted_until_ms);
        int rv = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        return rv == SQLITE_DONE;
    }

    bool DatabaseProxy::clearFloodMutes(const std::string &user_id) {
        MUTEX_LOCKER locker_sync_data(_SyncedBlockMemberList);
        sqlite3_stmt *stmt = nullptr;
        if (sqlite3_prepare_v2(mDb, "DELETE FROM flood_mute_table WHERE Friendid=?;", -1, &stmt,
                               nullptr) != SQLITE_OK) {
            return false;
        }
        sqlite3_bind_text(stmt, 1, user_id.c_str(), -1, SQLITE_TRANSIENT);
        int rv = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        return rv == SQLITE_DONE;
    }

    void DatabaseProxy::forEachFloodMute(int64_t since_ms,
                                         const std::function<void(const std::string &, int64_t, int64_t)> &fn) {
        MUTEX_LOCKER locker_sync_data(_SyncedBlockMemberList);
        sqlite3_stmt *stmt = nullptr;
        if (sqlite3_prepare_v2(mDb, "SELECT Friendid, MutedAt, MutedUntil FROM flood_mute_table"
                                    " WHERE MutedAt>? ORDER BY MutedAt;", -1, &stmt, nullptr) != SQLITE_OK) {
            return;
        }
        sqlite3_bind_int64(stmt, 1, since_ms);
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            const unsigned char *id = sqlite3_column_text(stmt, 0);
            if (!id) continue;
            fn(reinterpret_cast<const char *>(id), sqlite3_column_int64(stmt, 1),
               sqlite3_column_int64(stmt, 2));
        }
        sqlite3_finalize(stmt);
    }

    void DatabaseProxy::forEachMessageSince(std::time_t since_us,
                                            const std::function<void(const std::string &, const std::string &, std::time_t)> &fn) {
        MUTEX_LOCKER locker_sync_data(_SyncedMessageList);
        sqlite3_stmt *stmt = nullptr;
        // An Express copy counts at the time it was written (FloodGuard rule 4), as it did live.
        if (sqlite3_prepare_v2(mDb, "SELECT Friendid, Msg, CASE WHEN PostTimeStamp>0 AND PostTimeStamp<SendTimeStamp"
                                    " THEN PostTimeStamp ELSE SendTimeStamp END FROM message_table"
                                    " WHERE SendTimeStamp>? ORDER BY SendTimeStamp;", -1, &stmt,
                               nullptr) != SQLITE_OK) {
            Log::I(TAG, "forEachMessageSince prepare error: %s", sqlite3_errmsg(mDb));
            return;
        }
        sqlite3_bind_int64(stmt, 1, static_cast<sqlite3_int64>(since_us));
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            const unsigned char *id = sqlite3_column_text(stmt, 0);
            if (!id) continue;
            const void *blob = sqlite3_column_blob(stmt, 1);
            int len = sqlite3_column_bytes(stmt, 1);
            std::string msg = blob ? std::string(static_cast<const char *>(blob), static_cast<size_t>(len)) : "";
            fn(reinterpret_cast<const char *>(id), msg,
               static_cast<std::time_t>(sqlite3_column_int64(stmt, 2)));
        }
        sqlite3_finalize(stmt);
    }

    bool DatabaseProxy::upsertJoinRequest(const std::string &friendid, const std::string &name,
                                          const std::string &hello, int64_t at_ms, int64_t quiet_ms,
                                          int64_t &id, bool &is_new, bool &ignored) {
        MUTEX_LOCKER locker_sync_data(_SyncedBlockMemberList);
        id = 0;
        is_new = false;
        ignored = false;
        int64_t rejected_at = 0;
        sqlite3_stmt *stmt = nullptr;
        if (sqlite3_prepare_v2(mDb, "SELECT id, RejectedAt FROM join_request_table WHERE Friendid=?;", -1, &stmt,
                               nullptr) != SQLITE_OK) {
            return false;
        }
        sqlite3_bind_text(stmt, 1, friendid.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            id = sqlite3_column_int64(stmt, 0);
            rejected_at = sqlite3_column_int64(stmt, 1);
        }
        sqlite3_finalize(stmt);
        if (id && rejected_at > 0) {
            if (at_ms - rejected_at < quiet_ms) {
                ignored = true;
                return true;
            }
            // The quiet period is over: a fresh request with a fresh number.
            if (sqlite3_prepare_v2(mDb, "DELETE FROM join_request_table WHERE id=?;", -1, &stmt, nullptr) != SQLITE_OK) {
                return false;
            }
            sqlite3_bind_int64(stmt, 1, id);
            sqlite3_step(stmt);
            sqlite3_finalize(stmt);
            id = 0;
        }
        const char *sql = id ? "UPDATE join_request_table SET Name=?, Hello=?, RequestedAt=? WHERE id=?;"
                             : "INSERT INTO join_request_table(Name, Hello, RequestedAt, Friendid, Notified) VALUES(?,?,?,?,0);";
        if (sqlite3_prepare_v2(mDb, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            Log::I(TAG, "SQLite upsertJoinRequest prepare error: %s", sqlite3_errmsg(mDb));
            return false;
        }
        sqlite3_bind_text(stmt, 1, name.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, hello.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt, 3, at_ms);
        if (id) sqlite3_bind_int64(stmt, 4, id);
        else sqlite3_bind_text(stmt, 4, friendid.c_str(), -1, SQLITE_TRANSIENT);
        int rv = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        if (rv != SQLITE_DONE) return false;
        if (!id) {
            id = sqlite3_last_insert_rowid(mDb);
            is_new = true;
        }
        return true;
    }

    static chatrobot::JoinRequest joinRequestFromRow(sqlite3_stmt *stmt) {
        chatrobot::JoinRequest r;
        auto text = [&](int col) {
            const unsigned char *t = sqlite3_column_text(stmt, col);
            return t ? std::string(reinterpret_cast<const char *>(t)) : std::string();
        };
        r.id = sqlite3_column_int64(stmt, 0);
        r.friendid = text(1);
        r.name = text(2);
        r.hello = text(3);
        r.requested_at_ms = sqlite3_column_int64(stmt, 4);
        return r;
    }

    bool DatabaseProxy::getJoinRequest(int64_t id, chatrobot::JoinRequest &out) {
        MUTEX_LOCKER locker_sync_data(_SyncedBlockMemberList);
        sqlite3_stmt *stmt = nullptr;
        if (sqlite3_prepare_v2(mDb, "SELECT id, Friendid, Name, Hello, RequestedAt FROM join_request_table WHERE id=? AND RejectedAt=0;",
                               -1, &stmt, nullptr) != SQLITE_OK) {
            return false;
        }
        sqlite3_bind_int64(stmt, 1, id);
        bool found = false;
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            out = joinRequestFromRow(stmt);
            found = true;
        }
        sqlite3_finalize(stmt);
        return found;
    }

    std::vector<chatrobot::JoinRequest> DatabaseProxy::listJoinRequests() {
        MUTEX_LOCKER locker_sync_data(_SyncedBlockMemberList);
        std::vector<chatrobot::JoinRequest> out;
        sqlite3_stmt *stmt = nullptr;
        if (sqlite3_prepare_v2(mDb, "SELECT id, Friendid, Name, Hello, RequestedAt FROM join_request_table WHERE RejectedAt=0 ORDER BY id;",
                               -1, &stmt, nullptr) != SQLITE_OK) {
            return out;
        }
        while (sqlite3_step(stmt) == SQLITE_ROW) out.push_back(joinRequestFromRow(stmt));
        sqlite3_finalize(stmt);
        return out;
    }

    std::vector<chatrobot::JoinRequest> DatabaseProxy::listUnnotifiedJoinRequests() {
        MUTEX_LOCKER locker_sync_data(_SyncedBlockMemberList);
        std::vector<chatrobot::JoinRequest> out;
        sqlite3_stmt *stmt = nullptr;
        if (sqlite3_prepare_v2(mDb, "SELECT id, Friendid, Name, Hello, RequestedAt FROM join_request_table WHERE RejectedAt=0 AND Notified=0 ORDER BY id;",
                               -1, &stmt, nullptr) != SQLITE_OK) {
            return out;
        }
        while (sqlite3_step(stmt) == SQLITE_ROW) out.push_back(joinRequestFromRow(stmt));
        sqlite3_finalize(stmt);
        return out;
    }

    bool DatabaseProxy::rejectJoinRequest(int64_t id, int64_t at_ms) {
        MUTEX_LOCKER locker_sync_data(_SyncedBlockMemberList);
        sqlite3_stmt *stmt = nullptr;
        if (sqlite3_prepare_v2(mDb, "UPDATE join_request_table SET RejectedAt=? WHERE id=?;", -1, &stmt,
                               nullptr) != SQLITE_OK) {
            return false;
        }
        sqlite3_bind_int64(stmt, 1, at_ms > 0 ? at_ms : 1);
        sqlite3_bind_int64(stmt, 2, id);
        int rv = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        return rv == SQLITE_DONE;
    }

    bool DatabaseProxy::deleteJoinRequest(int64_t id) {
        MUTEX_LOCKER locker_sync_data(_SyncedBlockMemberList);
        sqlite3_stmt *stmt = nullptr;
        if (sqlite3_prepare_v2(mDb, "DELETE FROM join_request_table WHERE id=?;", -1, &stmt, nullptr) != SQLITE_OK) {
            return false;
        }
        sqlite3_bind_int64(stmt, 1, id);
        int rv = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        return rv == SQLITE_DONE;
    }

    bool DatabaseProxy::deleteJoinRequestsFrom(const std::string &friendid) {
        MUTEX_LOCKER locker_sync_data(_SyncedBlockMemberList);
        sqlite3_stmt *stmt = nullptr;
        if (sqlite3_prepare_v2(mDb, "DELETE FROM join_request_table WHERE Friendid=?;", -1, &stmt, nullptr) != SQLITE_OK) {
            return false;
        }
        sqlite3_bind_text(stmt, 1, friendid.c_str(), -1, SQLITE_TRANSIENT);
        int rv = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        return rv == SQLITE_DONE;
    }

    size_t DatabaseProxy::countJoinRequests(bool only_unnotified) {
        MUTEX_LOCKER locker_sync_data(_SyncedBlockMemberList);
        sqlite3_stmt *stmt = nullptr;
        const char *sql = only_unnotified ? "SELECT COUNT(*) FROM join_request_table WHERE Notified=0 AND RejectedAt=0;"
                                          : "SELECT COUNT(*) FROM join_request_table WHERE RejectedAt=0;";
        if (sqlite3_prepare_v2(mDb, sql, -1, &stmt, nullptr) != SQLITE_OK) return 0;
        size_t n = 0;
        if (sqlite3_step(stmt) == SQLITE_ROW) n = static_cast<size_t>(sqlite3_column_int64(stmt, 0));
        sqlite3_finalize(stmt);
        return n;
    }

    void DatabaseProxy::markJoinRequestsNotified() {
        MUTEX_LOCKER locker_sync_data(_SyncedBlockMemberList);
        sqlite3_exec(mDb, "UPDATE join_request_table SET Notified=1 WHERE Notified=0;", nullptr, nullptr, nullptr);
    }

    bool DatabaseProxy::setMetaText(const std::string &key, const std::string &value) {
        MUTEX_LOCKER locker_sync_data(_SyncedSignerList);
        const char *sql = "INSERT OR REPLACE INTO service_text(Key, Value) VALUES(?,?);";
        sqlite3_stmt *stmt = nullptr;
        if (sqlite3_prepare_v2(mDb, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            Log::I(DatabaseProxy::TAG, "SQLite setMetaText prepare error: %s", sqlite3_errmsg(mDb));
            return false;
        }
        sqlite3_bind_text(stmt, 1, key.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, value.c_str(), -1, SQLITE_TRANSIENT);
        int rv = sqlite3_step(stmt);
        sqlite3_finalize(stmt);
        return rv == SQLITE_DONE;
    }

    std::string DatabaseProxy::getMetaText(const std::string &key) {
        MUTEX_LOCKER locker_sync_data(_SyncedSignerList);
        const char *sql = "SELECT Value FROM service_text WHERE Key=?;";
        sqlite3_stmt *stmt = nullptr;
        std::string value;
        if (sqlite3_prepare_v2(mDb, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            return value;
        }
        sqlite3_bind_text(stmt, 1, key.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            const unsigned char *v = sqlite3_column_text(stmt, 0);
            if (v) value = reinterpret_cast<const char *>(v);
        }
        sqlite3_finalize(stmt);
        return value;
    }

    int DatabaseProxy::callback(void *context, int argc, char **argv, char **azColName) {
        auto database_proxy = reinterpret_cast<DatabaseProxy *>(context);
        int i;
        for (i = 0; i < argc; ++i) {
            Log::I(DatabaseProxy::TAG, "database %s = %s\n", azColName[i],
                   argv[i] ? argv[i] : "NULL");
        }
        return 0;
    }

    bool DatabaseProxy::closeDb() {
        if (mDb != nullptr) {
            sqlite3_close(mDb);
        }
        return true;
    }

    void DatabaseProxy::syncGroupInfo() {
        //查询一条记录
        char **azResult;   //二维数组存放结果
        char *errMsg = NULL;
        int nrow;          /* Number of result rows written here */
        int ncolumn;
        std::string t_strSql;
        t_strSql = "select * from group_info_table where id=1;";
        /*step 2: sql语句对象。*/
        sqlite3_stmt *pStmt;
        int rc = sqlite3_prepare_v2(
                mDb, //数据库连接对象
                t_strSql.c_str(), //指向原始sql语句字符串
                strlen(t_strSql.c_str()), //
                &pStmt,
                NULL
        );
        if (rc != SQLITE_OK) {
            Log::I(TAG, "sqlite3_prepare_v2 error:%s", sqlite3_errmsg(mDb));
            return;
        }

        rc = sqlite3_get_table(mDb, t_strSql.c_str(), &azResult, &nrow, &ncolumn, &errMsg);
        if (rc == SQLITE_OK) {
            Log::I(TAG, "syncGroupInfo, successful sql:%s", t_strSql.c_str());
        } else {
            Log::I(TAG, "syncGroupInfo, Can't get table: %s", sqlite3_errmsg(mDb));
            return;
        }
        Log::I(TAG, "syncGroupInfo,nrow:%d, ncolumn:%d", nrow, ncolumn);
        if (nrow != 0 && ncolumn != 0) {     //有查询结果,不包含表头所占行数
            for (int i = 1; i <= nrow; i++) {        // 第0行为数据表头
                mNickName =  std::make_shared<std::string>(azResult[2*i + 1]);
                Log::I(TAG, "syncGroupInfo,azResult[2*i + 0]:%s, azResult[2*i + 1]: %s", azResult[2*i + 0],azResult[2*i + 1]);
                break;
            }
        }
        if (mNickName.get() != nullptr) {
            Log::I(TAG, "syncGroupInfo,mNickName: %s", mNickName->c_str());
        }

        sqlite3_free_table(azResult);
        sqlite3_finalize(pStmt);     //销毁一个SQL语句对象
    }

    void DatabaseProxy::syncBlockList() {
        MUTEX_LOCKER locker_sync_data(_SyncedBlockMemberList);
        //查询一条记录
        char **azResult;   //二维数组存放结果
        char *errMsg = NULL;
        int nrow;          /* Number of result rows written here */
        int ncolumn;
        std::string t_strSql;
        t_strSql = "select * from block_member_table order by id asc";
        /*step 2: sql语句对象。*/
        sqlite3_stmt *pStmt;
        int rc = sqlite3_prepare_v2(
                mDb, //数据库连接对象
                t_strSql.c_str(), //指向原始sql语句字符串
                strlen(t_strSql.c_str()), //
                &pStmt,
                NULL
        );
        if (rc != SQLITE_OK) {
            Log::I(TAG, "sqlite3_prepare_v2 error:%s", sqlite3_errmsg(mDb));
            return;
        }

        rc = sqlite3_get_table(mDb, t_strSql.c_str(), &azResult, &nrow, &ncolumn, &errMsg);
        if (rc == SQLITE_OK) {
            Log::I(TAG, "syncMemberList, successful sql:%s", t_strSql.c_str());
        } else {
            Log::I(TAG, "syncMemberList, Can't get table: %s", sqlite3_errmsg(mDb));
            return;
        }

        if (nrow != 0 && ncolumn != 0) {     //有查询结果,不包含表头所占行数
            for (int i = 1; i <= nrow; i++) {        // 第0行为数据表头
                mBlockMemberList->push_back(std::make_shared<MemberInfo>(
                        std::make_shared<std::string>(azResult[2*i + 1]),
                        std::make_shared<std::string>(""),
                        1,//初始化时为offline
                        0));
            }
        }

        sqlite3_free_table(azResult);
        sqlite3_finalize(pStmt);     //销毁一个SQL语句对象
    }

    void DatabaseProxy::syncAgentList() {
        MUTEX_LOCKER locker_sync_data(_SyncedAgentList);
        mAgentMap->clear();
        char **azResult;
        char *errMsg = NULL;
        int nrow;
        int ncolumn;
        std::string t_strSql;
        t_strSql = "select * from agent_table order by id asc";
        sqlite3_stmt *pStmt;
        int rc = sqlite3_prepare_v2(
                mDb,
                t_strSql.c_str(),
                strlen(t_strSql.c_str()),
                &pStmt,
                NULL
        );
        if (rc != SQLITE_OK) {
            Log::I(TAG, "sqlite3_prepare_v2 error:%s", sqlite3_errmsg(mDb));
            return;
        }

        rc = sqlite3_get_table(mDb, t_strSql.c_str(), &azResult, &nrow, &ncolumn, &errMsg);
        if (rc != SQLITE_OK) {
            Log::I(TAG, "syncAgentList, Can't get table: %s", sqlite3_errmsg(mDb));
            sqlite3_finalize(pStmt);
            return;
        }

        if (nrow != 0 && ncolumn != 0) {
            for (int i = 1; i <= nrow; i++) {
                std::string user_id = azResult[3 * i + 1];
                std::string address = azResult[3 * i + 2];
                (*mAgentMap.get())[user_id] = address;
            }
        }

        sqlite3_free_table(azResult);
        sqlite3_finalize(pStmt);
    }
    void DatabaseProxy::syncSignerList() {
        MUTEX_LOCKER locker_sync_data(_SyncedSignerList);
        mSignerList->clear();
        const char *sql = "select UserId from signer_table order by id asc";
        sqlite3_stmt *stmt = nullptr;
        if (sqlite3_prepare_v2(mDb, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            Log::I(TAG, "syncSignerList prepare error: %s", sqlite3_errmsg(mDb));
            return;
        }
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            const unsigned char *user_id = sqlite3_column_text(stmt, 0);
            if (user_id != nullptr) {
                mSignerList->push_back(std::string(reinterpret_cast<const char *>(user_id)));
            }
        }
        sqlite3_finalize(stmt);
    }

    void DatabaseProxy::syncMemberList() {
        MUTEX_LOCKER locker_sync_data(_SyncedMemberList);
        // Loaded once, when the group starts. Nobody is connected yet: every member is
        // offline until the SDK reports a connection (OnCarrierFriendConnection). The stored
        // Status is whatever it was when the process last ran, and trusting it made a group
        // that restarted send the creator's join card to a phone that wasn't connected, mark
        // it delivered and skip the "requests waiting" note on reconnect (Noor's request #4
        // to healthcare, 2026-12-08 16:47 PT; every member there read "online").
        sqlite3_exec(mDb, "UPDATE member_table SET Status=1;", nullptr, nullptr, nullptr);
        //查询一条记录
        char **azResult;   //二维数组存放结果
        char *errMsg = NULL;
        int nrow;          /* Number of result rows written here */
        int ncolumn;
        std::string t_strSql;
        t_strSql = "select * from member_table order by id asc";
        /*step 2: sql语句对象。*/
        sqlite3_stmt *pStmt;
        int rc = sqlite3_prepare_v2(
                mDb, //数据库连接对象
                t_strSql.c_str(), //指向原始sql语句字符串
                strlen(t_strSql.c_str()), //
                &pStmt,
                NULL
        );
        if (rc != SQLITE_OK) {
            Log::I(TAG, "sqlite3_prepare_v2 error:%s", sqlite3_errmsg(mDb));
            return;
        }

        rc = sqlite3_get_table(mDb, t_strSql.c_str(), &azResult, &nrow, &ncolumn, &errMsg);
        if (rc == SQLITE_OK) {
            Log::I(TAG, "syncMemberList, successful sql:%s", t_strSql.c_str());
        } else {
            Log::I(TAG, "syncMemberList, Can't get table: %s", sqlite3_errmsg(mDb));
            return;
        }

        if (nrow != 0 && ncolumn != 0) {     //有查询结果,不包含表头所占行数
            for (int i = 1; i <= nrow; i++) {        // 第0行为数据表头
                const int status = 1;   // offline until connected (see above)
                mMemberList->push_back(std::make_shared<MemberInfo>(
                        std::make_shared<std::string>(azResult[5*i + 1]),
                        std::make_shared<std::string>(azResult[5*i + 2]),
                        status,
                        atol(azResult[5*i + 4])));
            }
        }

        sqlite3_free_table(azResult);
        sqlite3_finalize(pStmt);     //销毁一个SQL语句对象
    }

    bool DatabaseProxy::startDb(const char *data_dir) {
        std::string strConn = std::string(data_dir) + "/chatrobot.db";
        char *errMsg = NULL;
        //打开一个数据库，如果改数据库不存在，则创建一个名字为databaseName的数据库文件
        int rv;
        rv = sqlite3_config(SQLITE_CONFIG_MULTITHREAD);
        if (rv != SQLITE_OK && rv != SQLITE_MISUSE) {
            Log::I(DatabaseProxy::TAG, "sqlite3_config error: %d\n", rv);
            return 1;
        }
        rv = sqlite3_open(strConn.c_str(), &mDb);
        if (rv != SQLITE_OK) {
            Log::I(DatabaseProxy::TAG, "Cannot open database: %s\n", sqlite3_errmsg(mDb));
            sqlite3_close(mDb);
            return 1;
        }
        char create_table[256] = "CREATE TABLE IF NOT EXISTS member_table(id INTEGER PRIMARY KEY AUTOINCREMENT,Friendid TEXT NOT NULL, NickName TEXT, Status INTEGER, MsgTimeStamp INTEGER)";
        rv = sqlite3_exec(mDb, create_table, callback, this, &errMsg);
        if (rv != SQLITE_OK) {
            Log::I(DatabaseProxy::TAG, "SQLite create_table statement execution error: %s\n",
                   errMsg);
            return 1;
        }
        char create_message_table[256] = "CREATE TABLE IF NOT EXISTS message_table (id INTEGER PRIMARY KEY AUTOINCREMENT,Friendid TEXT NOT NULL, Msg TEXT, SendTimeStamp INTEGER)";
        rv = sqlite3_exec(mDb, create_message_table, callback, this, &errMsg);
        if (rv != SQLITE_OK) {
            Log::I(DatabaseProxy::TAG,
                   "SQLite create_message_table statement execution error: %s\n", errMsg);
            return 1;
        }
        // feedback#20: the original send time; added to existing databases in place.
        sqlite3_exec(mDb, "ALTER TABLE message_table ADD COLUMN PostTimeStamp INTEGER", nullptr, nullptr, nullptr);
        char create_blackmember_table[256] = "CREATE TABLE IF NOT EXISTS block_member_table (id INTEGER PRIMARY KEY AUTOINCREMENT,Friendid TEXT NOT NULL)";
        rv = sqlite3_exec(mDb, create_blackmember_table, callback, this, &errMsg);
        if (rv != SQLITE_OK) {
            Log::I(DatabaseProxy::TAG,
                   "SQLite create_blackmember_table statement execution error: %s\n", errMsg);
            return 1;
        }
        char create_groupInfo_table[256] = "CREATE TABLE IF NOT EXISTS group_info_table (id INTEGER PRIMARY KEY AUTOINCREMENT,NickName TEXT NOT NULL)";
        rv = sqlite3_exec(mDb, create_groupInfo_table, callback, this, &errMsg);
        if (rv != SQLITE_OK) {
            Log::I(DatabaseProxy::TAG,
                   "SQLite group_info_table statement execution error: %s\n", errMsg);
            return 1;
        }
        char create_agent_table[256] = "CREATE TABLE IF NOT EXISTS agent_table (id INTEGER PRIMARY KEY AUTOINCREMENT,UserId TEXT NOT NULL UNIQUE,Address TEXT NOT NULL)";
        rv = sqlite3_exec(mDb, create_agent_table, callback, this, &errMsg);
        if (rv != SQLITE_OK) {
            Log::I(DatabaseProxy::TAG,
                   "SQLite agent_table statement execution error: %s\n", errMsg);
            return 1;
        }
        char create_signer_table[256] = "CREATE TABLE IF NOT EXISTS signer_table (id INTEGER PRIMARY KEY AUTOINCREMENT,UserId TEXT NOT NULL UNIQUE,AddedAt INTEGER)";
        rv = sqlite3_exec(mDb, create_signer_table, callback, this, &errMsg);
        if (rv != SQLITE_OK) {
            Log::I(DatabaseProxy::TAG,
                   "SQLite signer_table statement execution error: %s\n", errMsg);
            return 1;
        }
        rv = sqlite3_exec(mDb, "CREATE TABLE IF NOT EXISTS flood_mute_table (id INTEGER PRIMARY KEY AUTOINCREMENT, Friendid TEXT NOT NULL, MutedAt INTEGER, MutedUntil INTEGER)",
                          callback, this, &errMsg);
        if (rv != SQLITE_OK) {
            Log::I(DatabaseProxy::TAG, "SQLite flood_mute_table statement execution error: %s\n", errMsg);
            return 1;
        }
        rv = sqlite3_exec(mDb, "CREATE TABLE IF NOT EXISTS join_request_table (id INTEGER PRIMARY KEY AUTOINCREMENT, Friendid TEXT NOT NULL UNIQUE, Name TEXT, Hello TEXT, RequestedAt INTEGER, Notified INTEGER DEFAULT 0)",
                          callback, this, &errMsg);
        if (rv != SQLITE_OK) {
            Log::I(DatabaseProxy::TAG, "SQLite join_request_table statement execution error: %s\n", errMsg);
            return 1;
        }
        sqlite3_exec(mDb, "CREATE TABLE IF NOT EXISTS block_name_table (Friendid TEXT PRIMARY KEY, NickName TEXT)",
                     nullptr, nullptr, nullptr);
        // Added after the table first shipped to the stage group; harmless when present.
        sqlite3_exec(mDb, "ALTER TABLE join_request_table ADD COLUMN RejectedAt INTEGER DEFAULT 0",
                     nullptr, nullptr, nullptr);
        rv = sqlite3_exec(mDb, "CREATE TABLE IF NOT EXISTS service_text (Key TEXT PRIMARY KEY, Value TEXT)",
                          callback, this, &errMsg);
        if (rv != SQLITE_OK) {
            Log::I(DatabaseProxy::TAG, "SQLite service_text statement execution error: %s\n", errMsg);
            return 1;
        }
        const char *create_signer_proof_table = "CREATE TABLE IF NOT EXISTS signer_proof_table (id INTEGER PRIMARY KEY CHECK (id = 1), Signers TEXT NOT NULL, Proof TEXT NOT NULL, SignedAt INTEGER)";
        rv = sqlite3_exec(mDb, create_signer_proof_table, callback, this, &errMsg);
        if (rv != SQLITE_OK) {
            Log::I(DatabaseProxy::TAG,
                   "SQLite signer_proof_table statement execution error: %s\n", errMsg);
            return 1;
        }
        // Messages pulled from Express that were parked before this group
        // service pulled Express at all (see CarrierRobot::addMessgae): kept,
        // never relayed. service_meta holds small key/value state.
        const char *create_backlog_table = "CREATE TABLE IF NOT EXISTS express_backlog_table (id INTEGER PRIMARY KEY AUTOINCREMENT,Friendid TEXT NOT NULL, Msg BLOB, PostTimeStamp INTEGER, RecvTimeStamp INTEGER)";
        rv = sqlite3_exec(mDb, create_backlog_table, callback, this, &errMsg);
        if (rv != SQLITE_OK) {
            Log::I(DatabaseProxy::TAG,
                   "SQLite express_backlog_table statement execution error: %s\n", errMsg);
            return 1;
        }
        const char *create_cmd_seen = "CREATE TABLE IF NOT EXISTS express_command_seen (Friendid TEXT NOT NULL, PostUs INTEGER NOT NULL, BodyHash INTEGER NOT NULL, PRIMARY KEY (Friendid, PostUs, BodyHash))";
        rv = sqlite3_exec(mDb, create_cmd_seen, callback, this, &errMsg);
        if (rv != SQLITE_OK) {
            Log::I(DatabaseProxy::TAG,
                   "SQLite express_command_seen statement execution error: %s\n", errMsg);
            return 1;
        }
        const char *create_meta_table = "CREATE TABLE IF NOT EXISTS service_meta (Key TEXT PRIMARY KEY, Value INTEGER)";
        rv = sqlite3_exec(mDb, create_meta_table, callback, this, &errMsg);
        if (rv != SQLITE_OK) {
            Log::I(DatabaseProxy::TAG,
                   "SQLite service_meta statement execution error: %s\n", errMsg);
            return 1;
        }
        dedupeExpressBacklog();
        //同步Member信息
        syncMemberList();
        syncGroupInfo();
        syncBlockList();
        syncAgentList();
        syncSignerList();
        return 0;
    }

    std::time_t DatabaseProxy::getOrInitMeta(const std::string &key, std::time_t init_value) {
        MUTEX_LOCKER locker_sync_data(_SyncedMessageList);
        sqlite3_stmt *stmt = nullptr;
        std::time_t value = init_value;
        bool found = false;
        if (sqlite3_prepare_v2(mDb, "select Value from service_meta where Key=?;", -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(stmt, 1, key.data(), static_cast<int>(key.size()), SQLITE_TRANSIENT);
            if (sqlite3_step(stmt) == SQLITE_ROW) {
                value = static_cast<std::time_t>(sqlite3_column_int64(stmt, 0));
                found = true;
            }
        }
        sqlite3_finalize(stmt);
        if (!found) {
            stmt = nullptr;
            if (sqlite3_prepare_v2(mDb, "insert or replace into service_meta values(?, ?);", -1, &stmt, nullptr) == SQLITE_OK) {
                sqlite3_bind_text(stmt, 1, key.data(), static_cast<int>(key.size()), SQLITE_TRANSIENT);
                sqlite3_bind_int64(stmt, 2, static_cast<sqlite3_int64>(init_value));
                sqlite3_step(stmt);
            }
            sqlite3_finalize(stmt);
        }
        return value;
    }

    bool DatabaseProxy::hasMessageSince(const std::string &friend_id, const std::string &message,
                                        std::time_t since) {
        MUTEX_LOCKER locker_sync_data(_SyncedMessageList);
        sqlite3_stmt *stmt = nullptr;
        bool found = false;
        const char *sql = "select Msg from message_table where Friendid=? and SendTimeStamp>=?"
                          " and length(cast(Msg as blob))=?;";
        if (sqlite3_prepare_v2(mDb, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            Log::I(TAG, "hasMessageSince prepare error: %s", sqlite3_errmsg(mDb));
            return false;
        }
        sqlite3_bind_text(stmt, 1, friend_id.data(), static_cast<int>(friend_id.size()), SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt, 2, static_cast<sqlite3_int64>(since));
        sqlite3_bind_int64(stmt, 3, static_cast<sqlite3_int64>(message.size()));
        while (!found && sqlite3_step(stmt) == SQLITE_ROW) {
            const void *msg = sqlite3_column_blob(stmt, 0);
            const int len = sqlite3_column_bytes(stmt, 0);
            found = static_cast<size_t>(len) == message.size()
                    && (len == 0 || memcmp(msg, message.data(), message.size()) == 0);
        }
        sqlite3_finalize(stmt);
        return found;
    }

    bool DatabaseProxy::addExpressBacklog(const std::string &friend_id, const std::string &message,
                                          std::time_t post_time, std::time_t recv_time) {
        MUTEX_LOCKER locker_sync_data(_SyncedMessageList);
        sqlite3_stmt *stmt = nullptr;
        // Once per (sender, post time, length): the nodes re-deliver.
        const char *sql = "insert into express_backlog_table (Friendid, Msg, PostTimeStamp, RecvTimeStamp)"
                          " select ?1, ?2, ?3, ?4 where not exists (select 1 from express_backlog_table"
                          " where Friendid=?1 and PostTimeStamp=?3 and length(Msg)=?5);";
        if (sqlite3_prepare_v2(mDb, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            Log::I(TAG, "addExpressBacklog prepare error: %s", sqlite3_errmsg(mDb));
            return false;
        }
        sqlite3_bind_text(stmt, 1, friend_id.data(), static_cast<int>(friend_id.size()), SQLITE_TRANSIENT);
        sqlite3_bind_blob(stmt, 2, message.data(), static_cast<int>(message.size()), SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt, 3, static_cast<sqlite3_int64>(post_time));
        sqlite3_bind_int64(stmt, 4, static_cast<sqlite3_int64>(recv_time));
        sqlite3_bind_int64(stmt, 5, static_cast<sqlite3_int64>(message.size()));
        bool inserted = false;
        if (sqlite3_step(stmt) != SQLITE_DONE) {
            Log::I(TAG, "addExpressBacklog step error: %s", sqlite3_errmsg(mDb));
        } else {
            inserted = sqlite3_changes(mDb) > 0;
        }
        sqlite3_finalize(stmt);
        return inserted;
    }

    bool DatabaseProxy::rememberExpressCommand(const std::string &friend_id, int64_t post_us,
                                               uint64_t body_hash) {
        MUTEX_LOCKER locker_sync_data(_SyncedMessageList);
        sqlite3_stmt *stmt = nullptr;
        const char *sql = "insert or ignore into express_command_seen (Friendid, PostUs, BodyHash) values(?,?,?);";
        if (sqlite3_prepare_v2(mDb, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            Log::I(TAG, "rememberExpressCommand prepare error: %s", sqlite3_errmsg(mDb));
            return true;   // don't drop a command because the table failed
        }
        sqlite3_bind_text(stmt, 1, friend_id.data(), static_cast<int>(friend_id.size()), SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt, 2, static_cast<sqlite3_int64>(post_us));
        sqlite3_bind_int64(stmt, 3, static_cast<sqlite3_int64>(body_hash));
        bool first = true;
        if (sqlite3_step(stmt) != SQLITE_DONE) {
            Log::I(TAG, "rememberExpressCommand step error: %s", sqlite3_errmsg(mDb));
        } else {
            first = sqlite3_changes(mDb) > 0;
        }
        sqlite3_finalize(stmt);
        return first;
    }

    void DatabaseProxy::dedupeExpressBacklog() {
        MUTEX_LOCKER locker_sync_data(_SyncedMessageList);
        char *errMsg = NULL;
        // Rows a build before this one stored on every re-delivery.
        const char *sql = "delete from express_backlog_table where id not in (select min(id) from"
                          " express_backlog_table group by Friendid, PostTimeStamp, length(Msg));";
        if (sqlite3_exec(mDb, sql, callback, this, &errMsg) != SQLITE_OK) {
            Log::I(TAG, "dedupeExpressBacklog error: %s", errMsg);
        }
    }
}
