//
// Created by luocf on 2019/7/17.
//

#ifndef CHATROBOT_COMMON_VAR_H
#define CHATROBOT_COMMON_VAR_H
    constexpr int CONST_SERVICE_LIMIT_NUM = 12;
    constexpr int Command_Ready = 0;
    constexpr int CreateGroup = 1;
    constexpr int Command_UpdateAddress = 2;
    constexpr int Command_UpdateMemberCount = 3;
    constexpr int Command_UpdateNickName = 4;
    constexpr int Command_UpdateStatus = 5;
    constexpr int Command_WatchDog = 6;
    constexpr int Command_AgentAdd = 7;
    constexpr int Command_AgentRemove = 8;
    // Manager -> running service: set the group profile name without a restart.
    constexpr int Command_SetGroupName = 9;
    constexpr int CONST_ERROR_CODE_MAX_NUM = -1;

#endif //CHATROBOT_COMMON_VAR_H
