#include "AccountMgr.h"
#include "Channel.h"
#include "ChannelAppenders.h"
#include "CharacterDatabase.h"
#include "Chat.h"
#include "CustomConfig.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "GameTime.h"
#include "GameObject.h"
#include "GameObjectAI.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Group.h"
#include "Guild.h"
#include "Language.h"
#include "Log.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "Mail.h"
#include "ScriptMgr.h"
#include "SocialMgr.h"
#include "StringConvert.h"
#include "AchievementMgr.h"
#include "Item.h"
#include "SpellMgr.h"
#include "SpellInfo.h"
#include "World.h"
#include "WorldSession.h"
#include "ScriptedCreature.h"
#include "ScriptedGossip.h"

class HardcoreModePlayerScript : public PlayerScript
{
public:
    HardcoreModePlayerScript() : PlayerScript("HardcoreModePlayerScript") {}

    void OnLogin(Player* player, bool /**/) override
    {
        if (IsHardcoreEnabled() && IsHardcorePlayer(player))
        {
            UpdateLevelChallenges(player);
            ChatHandler(player->GetSession()).SendSysMessage("Вы играете в HARDCORE режиме! Смерть = удаление персонажа!");
        if (HasExtraLife(player))
            {
                ChatHandler(player->GetSession()).SendSysMessage(
                    "|cff00ff00У вас есть дополнительная жизнь! При смерти вы воскреснете с 50% здоровья, но потеряете этот бонус.|r");
            }
			CheckMissingLevelRewards(player);
        //CheckTimeRewards(player); // Проверяем награды за время
            // Добавляем визуальные эффекты
          //  player->CastSpell(player, HARDCORE_AURA_SPELL, true);
        }

        /* if (Group* group = player->GetGroup())
         {
             group->RemoveMember(player->GetGUID());
             ChatHandler(player->GetSession()).SendSysMessage(
                 "|cffff0000[HARDCORE] Вы автоматически покинули группу.|r");
         }*/
    }

void OnUpdate(Player* player, uint32 diff) override
{
    if (!IsHardcorePlayer(player))
        return;

    static std::unordered_map<uint32, uint32> playerTimers;
    uint32 playerGuid = player->GetGUID().GetCounter();

    playerTimers[playerGuid] += diff;

    // Обновляем время каждые 60 секунд
    if (playerTimers[playerGuid] >= 1000)
    {
       // UpdatePlaytime(player);
       // CheckTimeRewards(player); // Раскомментируем эту строку
        playerTimers[playerGuid] = 0;
    }
}

uint32 GetPlayerTotalTime(Player* player)
{
    // Если нет записи в hardcore_playtime, возвращаем базовое время
    return player->GetTotalPlayedTime();
}

    void CheckTimeRewards(Player* player)
    {
        uint32 totalTime = GetPlayerTotalTime(player);

        QueryResult rewards = CharacterDatabase.Query(
            "SELECT id, required_time, item_id, item_count, money, title_id, achievement_id, spell_id, name, experience "
            "FROM hardcore_time_rewards WHERE enabled = 1 ORDER BY required_time");

        if (!rewards)
            return;

        do
        {
            Field* fields = rewards->Fetch();
            uint32 rewardId = fields[0].GetUInt32();
            uint32 requiredTime = fields[1].GetUInt32();

            if (totalTime >= requiredTime && !HasClaimedTimeReward(player, rewardId))
            {
                GiveTimeReward(player, rewardId, fields);
            }
        }
        while (rewards->NextRow());
    }

    bool HasClaimedTimeReward(Player* player, uint32 rewardId)
    {
        QueryResult result = CharacterDatabase.PQuery(
            "SELECT 1 FROM hardcore_rewards_claimed WHERE guid = {} AND reward_id = {}",
            player->GetGUID().GetCounter(), rewardId);

        return result != nullptr;
    }

    void GiveTimeReward(Player* player, uint32 rewardId, Field* fields)
    {
        uint32 itemId = fields[2].GetUInt32();
        uint32 itemCount = fields[3].GetUInt32();
        uint32 money = fields[4].GetUInt32();
        uint32 titleId = fields[5].GetUInt32();
        uint32 achievementId = fields[6].GetUInt32();
        uint32 spellId = fields[7].GetUInt32();
        std::string name = fields[8].GetString();
		uint32 experience = fields[9].GetUInt32();

        // Выдаем предмет
        if (itemId)
        {
            ItemPosCountVec dest;
            InventoryResult msg = player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, itemId, itemCount);

            if (msg == EQUIP_ERR_OK)
            {
                Item* item = player->StoreNewItem(dest, itemId, true);
                if (item)
                {
                    player->SendNewItem(item, itemCount, true, false);
                }
            }
            else
            {
                // Отправляем по почте если инвентарь заполнен
                if (!SendRewardByMail(player, itemId, itemCount, "Награда Hardcore за время выживания", "Поздравляем! Вы получили награду: " + name))
                    return;
            }
        }

        // Выдаем деньги
        if (money)
        {
            player->ModifyMoney(money);
        }

        // Выдаем титул
        if (titleId)
        {
            CharTitlesEntry const* titleInfo = sDBCMgr->GetCharTitlesEntry(titleId);
            if (titleInfo)
            {
                player->SetTitle(titleInfo);
            }
        }

        // Выдаем достижение
        if (achievementId)
        {
            AchievementEntry const* achievement = sAchievementStore.LookupEntry(achievementId);
            if (achievement)
            {
                player->CompletedAchievement(achievement);
            }
        }

        // Применяем заклинание
        if (spellId)
        {
            player->CastSpell(player, spellId, true);
        }

        if (experience)
            {
                player->GiveXP(experience, nullptr, false);
            }
			
        // Сохраняем информацию о полученной награде
        CharacterDatabase.PExecute(
            "INSERT INTO hardcore_rewards_claimed (guid, reward_id, claimed_time, playtime_when_claimed) "
            "VALUES ({}, {}, {}, {})",
            player->GetGUID().GetCounter(), rewardId, GameTime::GetGameTime(), GetPlayerTotalTime(player));

        // Уведомляем игрока
        ChatHandler(player->GetSession()).PSendSysMessage(
            "|cff00ff00[HARDCORE] Вы получили награду за время выживания: %s|r", name.c_str());

        // Объявление всему серверу
        std::string announcement = "|cff00ff00Игрок " + player->GetName() +
            " получил hardcore награду: " + name + "!|r";
        sWorld->SendServerMessage(SERVER_MSG_STRING, announcement.c_str());
    }

    static bool SendRewardByMail(Player* player, uint32 itemId, uint32 itemCount,
        const std::string& subject, const std::string& body)
    {
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        Item* mailItem = Item::CreateItem(itemId, itemCount, player);
        if (!mailItem)
        {
            TC_LOG_ERROR("scripts", "Failed to create hardcore reward item %u x%u for player %s",
                itemId, itemCount, player->GetName().c_str());
            return false;
        }

        mailItem->SaveToDB(trans);

        MailDraft draft(subject, body);
        draft.AddItem(mailItem);
        draft.SendMailTo(trans, MailReceiver(player, player->GetGUID().GetCounter()),
            MailSender(MAIL_NORMAL, 0, MAIL_STATIONERY_GM), MAIL_CHECK_MASK_NOT_RETURNABLE);
        CharacterDatabase.CommitTransaction(trans);

        ChatHandler(player->GetSession()).SendSysMessage(
            "|cff00ff00[HARDCORE] Ваш инвентарь заполнен. Награда отправлена по почте.|r");
        return true;
    }

void CheckMissingLevelRewards(Player* player)
{
    uint8 currentLevel = player->GetLevel();

    // Получаем список всех доступных наград
    QueryResult rewards = CharacterDatabase.PQuery(
        "SELECT level FROM hardcore_level_rewards WHERE level <= {} ORDER BY level", currentLevel);

    if (!rewards)
        return;

    do
    {
        Field* fields = rewards->Fetch();
        uint8 rewardLevel = fields[0].GetUInt8();

        // Проверяем, получил ли игрок эту награду
        if (!HasReceivedLevelReward(player, rewardLevel))
        {
            // Выдаем пропущенную награду
            GiveHardcoreLevelReward(player, rewardLevel);
        }
    }
    while (rewards->NextRow());
}

void OnLevelChanged(Player* player, uint8 oldLevel) override
{
    if (!IsHardcorePlayer(player))
        return;

    uint8 newLevel = player->GetLevel();

    // Проверяем, достиг ли игрок нового уровня (не при понижении уровня)
    if (newLevel > oldLevel)
    {
        UpdateLevelChallenges(player);

        // Выдаем награду за достижение уровня
        GiveHardcoreLevelReward(player, newLevel);

        // Дополнительное уведомление
        ChatHandler(player->GetSession()).PSendSysMessage(
            "|cff00ff00[HARDCORE] Поздравляем с достижением уровня %u! Вы получили специальную награду.|r",
            newLevel);
    }
}

void GiveHardcoreLevelReward(Player* player, uint8 level)
{
    // Проверяем, не получил ли игрок уже эту награду
    if (HasReceivedLevelReward(player, level))
        return;

    // Получаем информацию о награде из БД
    QueryResult result = CharacterDatabase.PQuery(
        "SELECT item_id, item_count, money, title_id, achievement_id, spell_id "
        "FROM hardcore_level_rewards WHERE level = {}", level);

    if (!result)
        return;

    Field* fields = result->Fetch();
    uint32 itemId = fields[0].GetUInt32();
    uint32 itemCount = fields[1].GetUInt32();
    uint32 money = fields[2].GetUInt32();
    uint32 titleId = fields[3].GetUInt32();
    uint32 achievementId = fields[4].GetUInt32();
    uint32 spellId = fields[5].GetUInt32();

    // Выдаем предмет, если указан
    if (itemId)
    {
        // Проверяем шаблон предмета
        ItemTemplate const* itemTemplate = sObjectMgr->GetItemTemplate(itemId);
        if (!itemTemplate)
        {
            TC_LOG_ERROR("sql.sql","Hardcore reward: Item template %u not found!", itemId);
            return;
        }

        // Проверяем место в инвентаре
        ItemPosCountVec dest;
        InventoryResult msg = player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, itemId, itemCount);
        if (msg == EQUIP_ERR_OK)
        {
            // Создаем предмет
            Item* item = player->StoreNewItem(dest, itemId, true, GenerateItemRandomPropertyId(itemId));
            if (item)
            {
                player->SendNewItem(item, itemCount, true, false);

                // Пытаемся экипировать предмет, если это возможно
                if (itemTemplate->InventoryType != INVTYPE_NON_EQUIP)
                {
                    uint16 dest;
                    InventoryResult msg = player->CanEquipItem(item->GetSlot(), dest, item, false);
                    if (msg == EQUIP_ERR_OK)
                    {
                        player->EquipItem(dest, item, true);
                    }
                }
            }
        }
        else if (!SendRewardByMail(player, itemId, itemCount, "Награда Hardcore за уровень",
            "Поздравляем с достижением " + std::to_string(level) + " уровня!"))
        {
            return;
        }
    }

    // Выдаем деньги
    if (money)
    {
        player->ModifyMoney(money);
    }

    // Выдаем титул
    if (titleId)
    {
        CharTitlesEntry const* titleInfo = sDBCMgr->GetCharTitlesEntry(titleId);
        if (titleInfo)
        {
            player->SetTitle(titleInfo);
        }
    }

    // Выдаем достижение
    if (achievementId)
    {
        AchievementEntry const* achievement = sAchievementStore.LookupEntry(achievementId);
        if (achievement)
        {
            player->CompletedAchievement(achievement);
        }
    }

    // Применяем заклинание (например, телепорт)
    if (spellId)
    {
        SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
        if (spellInfo)
        {
            player->CastSpell(player, spellId, true);
        }
    }

    // Сохраняем информацию о полученной награде
    SaveReceivedLevelReward(player, level);
}

bool HasReceivedLevelReward(Player* player, uint8 level)
{
    QueryResult result = CharacterDatabase.PQuery(
        "SELECT 1 FROM hardcore_rewards_received WHERE player_guid = {} AND level = {}",
        player->GetGUID().GetCounter(), level);

    return result != nullptr;
}

void SaveReceivedLevelReward(Player* player, uint8 level)
{
    CharacterDatabase.PExecute(
        "INSERT INTO hardcore_rewards_received (player_guid, level, received_at) "
        "VALUES ({}, {}, UNIX_TIMESTAMP())",
        player->GetGUID().GetCounter(), level);
}

    void OnPlayerKilledByCreature(Creature* killer, Player* killed) override
    {
        HandleHardcoreDeath(killed, killer);
    }

    void OnPVPKill(Player* killer, Player* killed) override
    {
        if (IsHardcorePlayer(killed))
        {
            HandleHardcoreDeath(killed, killer);
        }
    }

    void OnCreatureKill(Player* player, Creature* killed) override
    {
        if (IsHardcorePlayer(player))
        {
            if (killed)
                UpdateCreatureKillChallenges(player, killed);

            // Дополнительные награды за убийство в hardcore режиме
            //uint32 bonusXP = killed->GetExperience(player) * 0.5f; // +50% опыта
            //player->GiveXP(bonusXP, nullptr);

            // Шанс на дополнительный лут
            if (urand(1, 100) <= 10) // 10% шанс
            {
                ChatHandler(player->GetSession()).SendSysMessage("Hardcore бонус: дополнительный лут!");
                // Добавить логику дополнительного лута
            }
        }
    }

    void OnGiveXP(Player* player, uint32& amount, Unit* /*victim*/) override
    {
        if (IsHardcorePlayer(player))
        {
            // Бонус опыта для hardcore игроков
            amount = uint32(amount * sConfigMgr->GetFloatDefault("Hardcore.XPMultiplier", 1.5f));
        }
    }

private:
    // static const uint32 HARDCORE_AURA_SPELL = 61573; // Визуальная аура
    static const uint32 HARDCORE_FLAG = 0x10000000;  // Флаг в customFlags

    bool IsHardcoreEnabled()
    {
        return sConfigMgr->GetBoolDefault("Hardcore.Enable", false);
    }

    bool IsHardcorePlayer(Player* player)
    {
        //return player->GetPlayerFlags() & HARDCORE_FLAG;
        return player->HasFlag(PLAYER_FLAGS, HARDCORE_FLAG);
    }

    void UpdateCreatureKillChallenges(Player* player, Creature* killed)
    {
        QueryResult challenges = CharacterDatabase.PQuery(
            "SELECT id, target_count FROM hardcore_challenges "
            "WHERE enabled = 1 AND type = 1 AND (creature_entry = 0 OR creature_entry = {})",
            killed->GetEntry());

        if (!challenges)
            return;

        do
        {
            Field* fields = challenges->Fetch();
            uint32 challengeId = fields[0].GetUInt32();
            uint32 targetCount = fields[1].GetUInt32();

            CharacterDatabase.PExecute(
                "INSERT INTO hardcore_challenge_progress (guid, challenge_id, progress, target_count) "
                "VALUES ({}, {}, 1, {}) ON DUPLICATE KEY UPDATE "
                "progress = LEAST(progress + 1, target_count)",
                player->GetGUID().GetCounter(), challengeId, targetCount);
        }
        while (challenges->NextRow());
    }

    void UpdateLevelChallenges(Player* player)
    {
        QueryResult challenges = CharacterDatabase.PQuery(
            "SELECT id, target_count FROM hardcore_challenges "
            "WHERE enabled = 1 AND type = 2 AND target_count <= {}",
            player->GetLevel());

        if (!challenges)
            return;

        do
        {
            Field* fields = challenges->Fetch();
            uint32 challengeId = fields[0].GetUInt32();
            uint32 targetCount = fields[1].GetUInt32();

            CharacterDatabase.PExecute(
                "INSERT INTO hardcore_challenge_progress (guid, challenge_id, progress, target_count) "
                "VALUES ({}, {}, {}, {}) ON DUPLICATE KEY UPDATE "
                "progress = GREATEST(progress, VALUES(progress)), target_count = VALUES(target_count)",
                player->GetGUID().GetCounter(), challengeId, targetCount, targetCount);
        }
        while (challenges->NextRow());
    }

    bool HasExtraLife(Player* player)
    {
        QueryResult result = CharacterDatabase.PQuery(
            "SELECT has_extra_life FROM hardcore_extra_lives WHERE player_guid = {}",
            player->GetGUID().GetCounter()
        );

        return result && (*result)[0].GetBool();
    }

    void UseExtraLife(Player* player)
    {
        CharacterDatabase.PExecute(
            "UPDATE hardcore_extra_lives SET has_extra_life = 0 WHERE player_guid = {}",
            player->GetGUID().GetCounter()
        );
    }

    void HandleHardcoreDeath(Player* player, Unit* killer)
    {
        if (!IsHardcorePlayer(player))
            return;

        if (HasExtraLife(player))
        {
            // Воскрешаем игрока с 50% здоровья
            player->ResurrectPlayer(0.5f);
            player->SetHealth(player->GetMaxHealth() * 0.5f);

            // Убираем дополнительную жизнь
            UseExtraLife(player);

            // Уведомляем игрока
            ChatHandler(player->GetSession()).SendSysMessage(
                "|cffff0000Вы использовали дополнительную жизнь! Теперь вы воскрешены, но больше не сможете использовать этот шанс.|r");

            // Логируем использование дополнительной жизни
            LogHardcoreDeath(player, killer);
            return;
        }

        LogHardcoreDeath(player, killer);
        std::string announcement = "Hardcore игрок " + player->GetName() +
            " погиб! Персонаж будет удален.";
        sWorld->SendServerMessage(SERVER_MSG_STRING, announcement.c_str());

        DeleteHardcoreCharacter(player);

        player->SetFlag(PLAYER_FLAGS, PLAYER_FLAGS_GHOST);

        ChatHandler(player->GetSession()).SendSysMessage(
            "|cffff0000Ваш hardcore персонаж погиб! Персонаж будет удален через 10 секунд.|r");
    }

    void LogHardcoreDeath(Player* player, Unit* killer)
    {
        std::string killerName = killer ? killer->GetName() : "Unknown";
        uint32 level = player->GetLevel();
        uint32 playTime = player->GetTotalPlayedTime();

        CharacterDatabasePreparedStatement* stmt = CharacterDatabase.GetPreparedStatement(CHAR_INS_HARDCORE_DEATH);
        stmt->setUInt32(0, player->GetGUID().GetCounter());
        stmt->setString(1, player->GetName());
        stmt->setUInt32(2, level);
        stmt->setUInt32(3, playTime);
        stmt->setString(4, killerName);
        stmt->setUInt64(5, time(nullptr));
        CharacterDatabase.Execute(stmt);
    }

    static void DeleteHardcoreCharacter(Player* player)
    {
        if (WorldSession* session = player->GetSession())
        {
            session->KickPlayer("Вы погибли в режиме Hardcore.");

            uint32 guid = player->GetGUID().GetCounter();

            // Сразу удаляем
			if (sGameConfig->GetBoolConfig("config.hardcore.delcharacters"))
{
            Player::DeleteFromDB(ObjectGuid::Create<HighGuid::Player>(guid), 0, true, true);
}
            // Планируем удаление персонажа после отключения
           // uint32 guid = player->GetGUID().GetCounter();
           // sWorld->GetScheduler().Schedule(Milliseconds(5000), [guid](TaskContext /*context*/)
             //   {
               //     Player::DeleteFromDB(ObjectGuid::Create<HighGuid::Player>(guid), 0, true, true);
              //  });
        }
    }
};

class hardcore_trade_restrictions : public PlayerScript
{
public:
    hardcore_trade_restrictions() : PlayerScript("hardcore_trade_restrictions") {}

    // Проверяем при обновлении игрока
    void OnUpdate(Player* player, uint32 /*diff*/) override
    {
        // Проверяем активную торговлю каждые несколько секунд
        //static uint32 lastCheck = 0;
        //if (lastCheck++ % 100 != 0) // Проверяем не каждый тик
        //    return;

        if (IsHardcorePlayer(player) && player->GetTrader())
        {
            CancelTrade(player);
        }
    }

private:
    bool IsHardcorePlayer(Player* player)
    {
        return player->HasFlag(PLAYER_FLAGS, 0x10000000);
    }

    void CancelTrade(Player* player)
    {
        TradeStatusInfo info;

        if (Player* trader = player->GetTrader())
        {
            info.Status = TRADE_STATUS_TRADE_CANCELED;
            // Отменяем торговлю для обеих сторон
            player->GetSession()->SendTradeStatus(info);
            trader->GetSession()->SendTradeStatus(info);

            // Очищаем торговлю
            player->TradeCancel(false);

            // Уведомляем игроков
            ChatHandler(player->GetSession()).SendSysMessage(
                "|cffff0000[HARDCORE] Торговля отменена! Hardcore игроки не могут торговать.|r");
            ChatHandler(trader->GetSession()).SendSysMessage(
                "|cffff0000Торговля отменена! Ваш партнер играет в hardcore режиме.|r");
        }
    }
};

class hardcore_activator_ai : public GameObjectScript
{
public:
    hardcore_activator_ai() : GameObjectScript("hardcore_activator_ai") {}

    struct hardcore_activator_aiAI : public GameObjectAI
    {
        hardcore_activator_aiAI(GameObject* go) : GameObjectAI(go) {}


        bool OnGossipHello(Player* player) override
        {
            if (!player)
                return false;

            if (player->HasFlag(PLAYER_FLAGS, 0x10000000))
            {
                AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Отключить режим Hardcore", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_INFO_DEF + 1);
                SendGossipMenuFor(player, DEFAULT_GOSSIP_MESSAGE, me->GetGUID());
            }
            else if (sConfigMgr->GetBoolDefault("Hardcore.Enable", false) && player->GetLevel() <= 1)
            {
                AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Включить режим Hardcore", GOSSIP_SENDER_MAIN, GOSSIP_ACTION_INFO_DEF + 2);
                SendGossipMenuFor(player, DEFAULT_GOSSIP_MESSAGE, me->GetGUID());
            }

            return true;
        }

        bool OnGossipSelect(Player* player, uint32 /*menu_id*/, uint32 gossipListId) override
        {
            uint32 sender = player->PlayerTalkClass->GetGossipOptionSender(gossipListId);
            uint32 action = player->PlayerTalkClass->GetGossipOptionAction(gossipListId);
            return GossipSelect(player, sender, action);
        }

        bool GossipSelect(Player* player, uint32 /*sender*/, uint32 action)
        {
            player->PlayerTalkClass->ClearMenus();

            switch (action)
            {
            case GOSSIP_ACTION_INFO_DEF + 1: // off Hardcore
                player->RemoveFlag(PLAYER_FLAGS, 0x10000000);
                player->SaveToDB();
                SendGossipMenuFor(player, DEFAULT_GOSSIP_MESSAGE, me->GetGUID());
                ChatHandler(player->GetSession()).SendSysMessage("Режим Hardcore отключён.");
                CloseGossipMenuFor(player);
                break;

            case GOSSIP_ACTION_INFO_DEF + 2: // on Hardcore
                if (!sConfigMgr->GetBoolDefault("Hardcore.Enable", false) || player->GetLevel() > 1)
                {
                    ChatHandler(player->GetSession()).SendSysMessage("Режим Hardcore недоступен: проверьте настройки сервера и уровень персонажа.");
                    CloseGossipMenuFor(player);
                    break;
                }

                player->SetFlag(PLAYER_FLAGS, 0x10000000);
                player->SaveToDB();
                SendGossipMenuFor(player, DEFAULT_GOSSIP_MESSAGE, me->GetGUID());
                ChatHandler(player->GetSession()).SendSysMessage("Режим Hardcore включён. Удачи!");
                CloseGossipMenuFor(player);
                break;
            }
            return true;
        }

    };

    GameObjectAI* GetAI(GameObject* go) const override
    {
        return new hardcore_activator_aiAI(go);
    }
};

class npc_hardcore_time_rewards : public CreatureScript
{
public:
    npc_hardcore_time_rewards() : CreatureScript("npc_hardcore_time_rewards") { }

    struct npc_hardcore_time_rewardsAI : public ScriptedAI
    {
        npc_hardcore_time_rewardsAI(Creature* me) : ScriptedAI(me) { }

    bool OnGossipHello(Player* player) override
    {
        if (!IsHardcorePlayer(player))
        {
            AddGossipItemFor(player, GOSSIP_ICON_CHAT,
                "Извините, эти награды только для hardcore игроков!",
                GOSSIP_SENDER_MAIN, 1);
            SendGossipMenuFor(player, DEFAULT_GOSSIP_MESSAGE, me->GetGUID());
            return true;
        }

        AddGossipItemFor(player, GOSSIP_ICON_VENDOR, "Показать доступные награды", GOSSIP_SENDER_MAIN, 1);
        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Моя статистика", GOSSIP_SENDER_MAIN, 2);
        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Получить награды", GOSSIP_SENDER_MAIN, 3);
        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "История наград", GOSSIP_SENDER_MAIN, 4);
        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Hardcore-задания", GOSSIP_SENDER_MAIN, 5);

        SendGossipMenuFor(player, DEFAULT_GOSSIP_MESSAGE, me->GetGUID());
        return true;
    }

    //bool OnGossipSelect(Player* player, Creature* creature, uint32 /*sender*/, uint32 action) override
    bool OnGossipSelect(Player* player, uint32 /*menu_id*/, uint32 gossipListId) override
    {
        uint32 sender = player->PlayerTalkClass->GetGossipOptionSender(gossipListId);
        uint32 action = player->PlayerTalkClass->GetGossipOptionAction(gossipListId);
        return GossipSelect(player, sender, action);
    }

    bool GossipSelect(Player* player, uint32 /*sender*/, uint32 action)
    {
        player->PlayerTalkClass->ClearMenus();

        switch (action)
        {
            case 1:
                ShowAvailableRewards(player, me);
                break;
            case 2:
                ShowPlayerStats(player, me);
                break;
            case 3:
                ClaimRewards(player);
                break;
            case 4:
                ShowRewardHistory(player, me);
                break;
            case 5:
                ShowChallenges(player, me);
                break;
            default:
                if (action >= 10000)
                    ClaimChallenge(player, action - 10000, me);
                else
                    OnGossipHello(player);
                break;
        }
        return true;
    }

private:
    void ShowChallenges(Player* player, Creature* me)
    {
        QueryResult challenges = CharacterDatabase.PQuery(
            "SELECT c.id, c.name, c.description, c.target_count, c.reward_money, "
            "c.reward_item, c.reward_item_count, COALESCE(p.progress, 0), COALESCE(p.claimed, 0) "
            "FROM hardcore_challenges c LEFT JOIN hardcore_challenge_progress p "
            "ON p.challenge_id = c.id AND p.guid = {} "
            "WHERE c.enabled = 1 ORDER BY c.id",
            player->GetGUID().GetCounter());

        if (!challenges)
        {
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Задания пока не настроены", GOSSIP_SENDER_MAIN, 0);
        }
        else
        {
            do
            {
                Field* fields = challenges->Fetch();
                uint32 challengeId = fields[0].GetUInt32();
                std::string name = fields[1].GetString();
                std::string description = fields[2].GetString();
                uint32 targetCount = fields[3].GetUInt32();
                uint32 rewardMoney = fields[4].GetUInt32();
                uint32 rewardItem = fields[5].GetUInt32();
                uint32 rewardItemCount = fields[6].GetUInt32();
                uint32 progress = fields[7].GetUInt32();
                bool claimed = fields[8].GetBool();

                std::string status = claimed ? "[Получено]" :
                    (progress >= targetCount ? "[Награда доступна]" : "[В процессе]");
                std::string text = status + " " + name + " (" + std::to_string(progress) + "/" +
                    std::to_string(targetCount) + "): " + description;
                if (rewardMoney)
                    text += " Награда: " + std::to_string(rewardMoney / 10000) + " золота";
                if (rewardItem)
                    text += " Предмет: " + std::to_string(rewardItem) + " x" + std::to_string(rewardItemCount);
                AddGossipItemFor(player, GOSSIP_ICON_CHAT, text, GOSSIP_SENDER_MAIN, 10000 + challengeId);
            }
            while (challenges->NextRow());
        }

        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Назад", GOSSIP_SENDER_MAIN, 0);
        SendGossipMenuFor(player, DEFAULT_GOSSIP_MESSAGE, me->GetGUID());
    }

    void ClaimChallenge(Player* player, uint32 challengeId, Creature* me)
    {
        if (!IsHardcorePlayer(player))
        {
            ChatHandler(player->GetSession()).SendSysMessage("Получать Hardcore-награды могут только участники режима.");
            CloseGossipMenuFor(player);
            return;
        }

        QueryResult challenge = CharacterDatabase.PQuery(
            "SELECT c.name, c.reward_item, c.reward_item_count, c.reward_money "
            "FROM hardcore_challenges c JOIN hardcore_challenge_progress p ON p.challenge_id = c.id "
            "WHERE c.id = {} AND p.guid = {} AND c.enabled = 1 "
            "AND p.progress >= p.target_count AND p.claimed = 0",
            challengeId, player->GetGUID().GetCounter());

        if (!challenge)
        {
            ChatHandler(player->GetSession()).SendSysMessage("Задание ещё не выполнено или награда уже получена.");
            ShowChallenges(player, me);
            return;
        }

        Field* fields = challenge->Fetch();
        std::string name = fields[0].GetString();
        uint32 itemId = fields[1].GetUInt32();
        uint32 itemCount = fields[2].GetUInt32();
        uint32 money = fields[3].GetUInt32();

        if (itemId)
        {
            ItemPosCountVec dest;
            if (player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, itemId, itemCount) == EQUIP_ERR_OK)
            {
                Item* item = player->StoreNewItem(dest, itemId, true);
                if (!item)
                {
                    ChatHandler(player->GetSession()).SendSysMessage("Не удалось выдать предмет награды.");
                    ShowChallenges(player, me);
                    return;
                }

                player->SendNewItem(item, itemCount, true, false);
            }
            else if (!HardcoreModePlayerScript::SendRewardByMail(player, itemId, itemCount,
                "Награда за Hardcore-задание", "Поздравляем! Вы выполнили задание: " + name))
            {
                ChatHandler(player->GetSession()).SendSysMessage("Не удалось отправить награду по почте.");
                ShowChallenges(player, me);
                return;
            }
        }

        if (money)
            player->ModifyMoney(money);

        CharacterDatabase.PExecute(
            "UPDATE hardcore_challenge_progress SET claimed = 1 "
            "WHERE guid = {} AND challenge_id = {} AND progress >= target_count AND claimed = 0",
            player->GetGUID().GetCounter(), challengeId);

        ChatHandler(player->GetSession()).PSendSysMessage("Вы получили награду за задание «%s».", name.c_str());
        ShowChallenges(player, me);
    }

    bool IsHardcorePlayer(Player* player)
    {
        return player->HasFlag(PLAYER_FLAGS, 0x10000000);
    }

   uint32 GetPlayerTotalTime(Player* player)
{
    // Если нет записи в hardcore_playtime, возвращаем базовое время
    return player->GetTotalPlayedTime();
}

    void ShowAvailableRewards(Player* player, Creature* me)
    {
        uint32 totalTime = GetPlayerTotalTime(player);

        QueryResult rewards = CharacterDatabase.Query(
            "SELECT id, required_time, name, description FROM hardcore_time_rewards "
            "WHERE enabled = 1 ORDER BY required_time");

        if (!rewards)
        {
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Награды не найдены", GOSSIP_SENDER_MAIN, 0);
        }
        else
        {
            do
            {
                Field* fields = rewards->Fetch();
                uint32 rewardId = fields[0].GetUInt32();
                uint32 requiredTime = fields[1].GetUInt32();
                std::string name = fields[2].GetString();
                std::string description = fields[3].GetString();

                uint32 hours = requiredTime / 3600;
                uint32 minutes = (requiredTime % 3600) / 60;

                std::string status = totalTime >= requiredTime ? "[Доступно]" : "[Недоступно]";
                bool claimed = HasClaimedReward(player, rewardId);
                if (claimed) status = "[Получено]";

                std::string gossipText = status + " " + name + " (" +
                    std::to_string(hours) + "ч " + std::to_string(minutes) + "м)";

                AddGossipItemFor(player, GOSSIP_ICON_CHAT, gossipText, GOSSIP_SENDER_MAIN, 100 + rewardId);
            }
            while (rewards->NextRow());
        }

        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Назад", GOSSIP_SENDER_MAIN, 0);
        SendGossipMenuFor(player, DEFAULT_GOSSIP_MESSAGE, me->GetGUID());
    }

    void ShowPlayerStats(Player* player, Creature* me)
    {
        uint32 totalTime = GetPlayerTotalTime(player);
        uint32 hours = totalTime / 3600;
        uint32 minutes = (totalTime % 3600) / 60;
        uint32 seconds = totalTime % 60;

        std::string timeStr = "Время выживания: " + std::to_string(hours) + "ч " +
                             std::to_string(minutes) + "м " + std::to_string(seconds) + "с";

        AddGossipItemFor(player, GOSSIP_ICON_CHAT, timeStr, GOSSIP_SENDER_MAIN, 1);

        // Показываем количество полученных наград
        QueryResult claimedCount = CharacterDatabase.PQuery(
            "SELECT COUNT(*) FROM hardcore_rewards_claimed WHERE guid = {}",
            player->GetGUID().GetCounter());

        if (claimedCount)
        {
            uint32 count = (*claimedCount)[0].GetUInt32();
            std::string rewardsStr = "Получено наград: " + std::to_string(count);
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, rewardsStr, GOSSIP_SENDER_MAIN, 1);
        }

        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Назад", GOSSIP_SENDER_MAIN, 0);
        SendGossipMenuFor(player, DEFAULT_GOSSIP_MESSAGE, me->GetGUID());
    }

    void ClaimRewards(Player* player)
    {
        uint32 totalTime = GetPlayerTotalTime(player);
        uint32 rewardsClaimed = 0;

        QueryResult rewards = CharacterDatabase.Query(
            "SELECT id, required_time, item_id, item_count, money, title_id, achievement_id, spell_id, name, experience "
            "FROM hardcore_time_rewards WHERE enabled = 1 ORDER BY required_time");

        if (!rewards)
        {
            ChatHandler(player->GetSession()).SendSysMessage("Награды не найдены!");
            OnGossipHello(player);
            return;
        }

        do
        {
            Field* fields = rewards->Fetch();
            uint32 rewardId = fields[0].GetUInt32();
            uint32 requiredTime = fields[1].GetUInt32();

            if (totalTime >= requiredTime && !HasClaimedReward(player, rewardId))
            {
                if (GiveTimeReward(player, rewardId, fields))
                    rewardsClaimed++;
            }
        }
        while (rewards->NextRow());

        if (rewardsClaimed > 0)
        {
            ChatHandler(player->GetSession()).PSendSysMessage(
                "Вы получили %u наград за время выживания!", rewardsClaimed);
        }
        else
        {
            ChatHandler(player->GetSession()).SendSysMessage(
                "Нет доступных наград для получения.");
        }

        OnGossipHello(player);
    }

    void ShowRewardHistory(Player* player, Creature* me)
    {
        QueryResult history = CharacterDatabase.PQuery(
            "SELECT r.name, c.claimed_time, c.playtime_when_claimed "
            "FROM hardcore_rewards_claimed c "
            "JOIN hardcore_time_rewards r ON c.reward_id = r.id "
            "WHERE c.guid = {} ORDER BY c.claimed_time DESC LIMIT 10",
            player->GetGUID().GetCounter());

        if (!history)
        {
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "История наград пуста", GOSSIP_SENDER_MAIN, 1);
        }
        else
        {
            do
            {
                Field* fields = history->Fetch();
                std::string name = fields[0].GetString();
                [[maybe_unused]] uint32 claimed_time = fields[1].GetUInt32();
                uint32 playtimeWhen = fields[2].GetUInt32();

                uint32 hours = playtimeWhen / 3600;
                uint32 minutes = (playtimeWhen % 3600) / 60;

                std::string historyText = name + " (при " + std::to_string(hours) +
                                        "ч " + std::to_string(minutes) + "м)";

                AddGossipItemFor(player, GOSSIP_ICON_CHAT, historyText, GOSSIP_SENDER_MAIN, 1);
            }
            while (history->NextRow());
        }

        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Назад", GOSSIP_SENDER_MAIN, 0);
        SendGossipMenuFor(player, DEFAULT_GOSSIP_MESSAGE, me->GetGUID());
    }

    bool HasClaimedReward(Player* player, uint32 rewardId)
    {
        QueryResult result = CharacterDatabase.PQuery(
            "SELECT 1 FROM hardcore_rewards_claimed WHERE guid = {} AND reward_id = {}",
            player->GetGUID().GetCounter(), rewardId);

        return result != nullptr;
    }

    bool GiveTimeReward(Player* player, uint32 rewardId, Field* fields)
    {
        uint32 itemId = fields[2].GetUInt32();
        uint32 itemCount = fields[3].GetUInt32();
        uint32 money = fields[4].GetUInt32();
        uint32 titleId = fields[5].GetUInt32();
        uint32 achievementId = fields[6].GetUInt32();
        uint32 spellId = fields[7].GetUInt32();
        std::string name = fields[8].GetString();
		uint32 experience = fields[9].GetUInt32();

        // Выдача предмета
        if (itemId)
        {
            ItemPosCountVec dest;
            InventoryResult msg = player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, itemId, itemCount);

            if (msg == EQUIP_ERR_OK)
            {
                Item* item = player->StoreNewItem(dest, itemId, true);
                if (item)
                {
                    player->SendNewItem(item, itemCount, true, false);
                }
            }
            else if (!HardcoreModePlayerScript::SendRewardByMail(player, itemId, itemCount,
                "Награда Hardcore за время выживания", "Поздравляем! Вы получили награду: " + name))
            {
                return false;
            }
        }

        // Выдача денег
        if (money)
        {
            player->ModifyMoney(money);
        }

        // Выдача титула
        if (titleId)
        {
            CharTitlesEntry const* titleInfo = sDBCMgr->GetCharTitlesEntry(titleId);
            if (titleInfo)
            {
                player->SetTitle(titleInfo);
            }
        }

        // Выдача достижения
        if (achievementId)
        {
            AchievementEntry const* achievement = sAchievementStore.LookupEntry(achievementId);
            if (achievement)
            {
                player->CompletedAchievement(achievement);
            }
        }

        // Применение заклинания
        if (spellId)
        {
            player->CastSpell(player, spellId, true);
        }

        if (experience)
            {
                player->GiveXP(experience, nullptr, false);
                me->Whisper("|cff00ff00[HARDCORE]|r Вы получили %u очков опыта!", LANG_UNIVERSAL, player, experience);
            }
			
        // Сохранение информации о полученной награде
        CharacterDatabase.PExecute(
            "INSERT INTO hardcore_rewards_claimed (guid, reward_id, claimed_time, playtime_when_claimed) "
            "VALUES ({}, {}, {}, {})",
            player->GetGUID().GetCounter(), rewardId, GameTime::GetGameTime(), GetPlayerTotalTime(player));
        return true;
    }
    };

    CreatureAI* GetAI(Creature* me) const override
    {
        return new npc_hardcore_time_rewardsAI(me);
    }
};



void AddSC_hardcore_mode()
{
    new HardcoreModePlayerScript();
    new hardcore_trade_restrictions();
	new hardcore_activator_ai();
	new npc_hardcore_time_rewards();
}

/*
#
#    Hardcore.Enable
#        Description: Enable hardcore mode functionality
#        Default:     0 (disabled)
#                     1 (enabled)

Hardcore.Enable = 1

#    Hardcore.XPMultiplier
#        Description: Experience multiplier for Hardcore characters
#        Default:     1.5

Hardcore.XPMultiplier = 1.5
*/
