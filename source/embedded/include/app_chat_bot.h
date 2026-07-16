/**
 * @file app_chat_bot.h
 * @brief AI chat and picture generation integration
 * @copyright Copyright (c) Tuya Inc.
 */
#ifndef __APP_CHAT_BOT_H__
#define __APP_CHAT_BOT_H__

#include "tuya_cloud_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize AI chat and picture modules
 * @return OPRT_OK on success
 */
OPERATE_RET app_chat_bot_init(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_CHAT_BOT_H__ */
