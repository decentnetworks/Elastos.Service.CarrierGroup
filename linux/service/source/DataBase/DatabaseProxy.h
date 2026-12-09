//
// Created by luocf on 2019/6/12.
//

#ifndef CHATROBOT_DB_PROXY_H
#define CHATROBOT_DB_PROXY_H

#include <string>
#include <map>
#include <vector>
#include <mutex>
#include <sqlite3.h>
#include <stdlib.h>
#include <iostream>
#include <memory>
#include <functional> // std::unique_ptr
#include <ctime>
#include <Tools/JoinRequests.h>
#include <regex>
#include "MessageInfo.h"
#include "MemberInfo.h"

namespace chatrobot {
    typedef std::lock_guard<std::mutex> MUTEX_LOCKER;
    typedef bool (*MessageListCallback)(void *context,
                                        std::shared_ptr<std::vector<std::shared_ptr<MessageInfo>>> message_list);

    class DatabaseProxy : std::enable_shared_from_this<DatabaseProxy> {
    public:

        DatabaseProxy();

        virtual ~DatabaseProxy();

        static constexpr const char *TAG = "DatabaseProxy";

        void updateMemberInfo(std::shared_ptr<std::string> friendid,
                              std::shared_ptr<std::string> nickname,
                              int status,
                              std::time_t time_stamp);

        std::shared_ptr<MemberInfo> getMemberInfo(std::shared_ptr<std::string> friendid);
        std::shared_ptr<MemberInfo> getMemberInfo(int index);
        std::shared_ptr<MemberInfo> getBlockMemberInfo(std::shared_ptr<std::string> friendid);
        std::shared_ptr<MemberInfo> getBlockMemberInfo(int index);
        std::shared_ptr<std::string> getGroupNickName();
        void updateGroupNickName(std::shared_ptr<std::string> nick_name);
        void
        addMessgae(std::shared_ptr<std::string> friend_id, std::string message,
                   std::time_t send_time, std::time_t post_time = 0);

        std::shared_ptr<std::vector<std::shared_ptr<MemberInfo>>> getFriendList();
        // A copy of the block list (block_member_table), for /unblock <name|number>.
        std::vector<std::shared_ptr<MemberInfo>> getBlockMemberListCopy();
        // Display name of a blocked user (block_name_table), so /unblock <name> works
        // after a restart; block_member_table itself only holds the userid.
        void setBlockName(const std::string& friendid, const std::string& name);
        std::string getBlockName(const std::string& friendid);

        bool removeMember(std::string friendid);
        bool deleteRemovedListMember(std::string friendid);
        bool inRemovedList(std::string friendid);
        bool startDb(const char *data_dir);
        bool closeDb();
        // A message from friend_id with exactly these bytes stored at or after since (us).
        bool hasMessageSince(const std::string &friend_id, const std::string &message, std::time_t since);
        // True when stored; false when this (sender, post time, length) is already kept.
        bool addExpressBacklog(const std::string &friend_id, const std::string &message,
                               std::time_t post_time, std::time_t recv_time);
        void dedupeExpressBacklog();
        // True the first time this offline command is seen (sender, post time, body
        // hash). False when Express hands the same one out again, so it is not run.
        bool rememberExpressCommand(const std::string &friend_id, int64_t post_us, uint64_t body_hash);
        // service_meta[key], set to init_value the first time.
        std::time_t getOrInitMeta(const std::string &key, std::time_t init_value);
        std::shared_ptr<std::vector<std::shared_ptr<MessageInfo>>>
        getMessages(std::shared_ptr<std::string> friend_id, std::time_t send_time, int max_limit);

        void addBlockMember(std::shared_ptr<MemberInfo> memberinfo);
        bool removeBlockMember(std::string friendid);
        bool addAgent(const std::string& user_id, const std::string& address);
        bool removeAgent(const std::string& user_id);
        bool hasAgent(const std::string& user_id);
        std::shared_ptr<std::string> getAgentAddress(const std::string& user_id);
        std::shared_ptr<std::vector<std::shared_ptr<std::string>>> getAgentUserIdList();
        bool addSigner(const std::string& user_id);
        bool removeSigner(const std::string& user_id);
        bool hasSigner(const std::string& user_id);
        std::shared_ptr<std::vector<std::shared_ptr<std::string>>> getSignerUserIdList();
        // The group key's signature over the signer list (signer_proof_table,
        // one row): `signers` is the exact comma-joined string that was signed,
        // `proof` is "<sigHex>.<ts>".
        bool setSignerProof(const std::string& signers, const std::string& proof, std::time_t signed_at);
        bool getSignerProof(std::string& signers, std::string& proof);
        // Small text state (service_text): e.g. "ens.name" = this group's beagles.eth name.
        bool setMetaText(const std::string& key, const std::string& value);
        // Flood guard state (feedback#21): mutes survive a restart; times in ms.
        bool addFloodMute(const std::string& user_id, int64_t muted_at_ms, int64_t muted_until_ms);
        bool clearFloodMutes(const std::string& user_id);
        void forEachFloodMute(int64_t since_ms,
                              const std::function<void(const std::string&, int64_t, int64_t)>& fn);
        // Forwarded messages since since_us (SendTimeStamp, microseconds), oldest first.
        void forEachMessageSince(std::time_t since_us,
                                 const std::function<void(const std::string&, const std::string&, std::time_t)>& fn);
        std::string getMetaText(const std::string& key);
        // Join requests held for the creator (join_request_table). upsert keeps the
        // number of an earlier request from the same userid; is_new says whether it
        // was new. Notified = the creator was told.
        // A request rejected less than quiet_ms ago is ignored (ignored = true): the
        // requester's client keeps re-sending it.
        bool upsertJoinRequest(const std::string& friendid, const std::string& name,
                               const std::string& hello, int64_t at_ms, int64_t quiet_ms,
                               int64_t& id, bool& is_new, bool& ignored);
        bool rejectJoinRequest(int64_t id, int64_t at_ms);
        bool getJoinRequest(int64_t id, chatrobot::JoinRequest& out);
        std::vector<chatrobot::JoinRequest> listJoinRequests();
        std::vector<chatrobot::JoinRequest> listUnnotifiedJoinRequests();   // waiting, card not yet seen
        bool deleteJoinRequest(int64_t id);
        bool deleteJoinRequestsFrom(const std::string& friendid);
        size_t countJoinRequests(bool only_unnotified);
        void markJoinRequestsNotified();
    private:
        std::mutex _SyncedGroupInfo;
        std::mutex _SyncedMemberList;
        std::mutex _SyncedBlockMemberList;
        std::mutex _SyncedMessageList;
        std::mutex _SyncedAgentList;
        std::shared_ptr<std::string> mNickName;
        sqlite3 *mDb;
        std::shared_ptr<std::vector<std::shared_ptr<MemberInfo>>> mBlockMemberList;
        std::shared_ptr<std::vector<std::shared_ptr<MemberInfo>>> mMemberList;
        std::shared_ptr<std::vector<std::shared_ptr<MemberInfo>>> mRemovedMemberList;
        std::shared_ptr<std::vector<std::shared_ptr<MessageInfo>>> mMessageList;
        std::shared_ptr<std::map<std::string, std::string>> mAgentMap;
        std::mutex _SyncedSignerList;
        std::shared_ptr<std::vector<std::string>> mSignerList;
        void syncBlockList();
        void syncMemberList();
        void syncGroupInfo();
        void syncAgentList();
        void syncSignerList();
        static int callback(void *context, int argc, char **argv, char **azColName);

    };

}
#endif //CHATROBOT_DB_PROXY_H
