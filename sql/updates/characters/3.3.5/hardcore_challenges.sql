-- Configurable objectives and per-character progress for Hardcore challenges.
CREATE TABLE IF NOT EXISTS `hardcore_challenges` (
  `id` int unsigned NOT NULL AUTO_INCREMENT,
  `name` varchar(100) NOT NULL,
  `description` varchar(255) NOT NULL,
  `type` tinyint unsigned NOT NULL COMMENT '1 = creature kills, 2 = reach level',
  `creature_entry` int unsigned NOT NULL DEFAULT 0 COMMENT '0 = any creature; used by type 1',
  `target_count` int unsigned NOT NULL,
  `reward_item` int unsigned NOT NULL DEFAULT 0,
  `reward_item_count` int unsigned NOT NULL DEFAULT 0,
  `reward_money` int unsigned NOT NULL DEFAULT 0,
  `enabled` tinyint unsigned NOT NULL DEFAULT 1,
  PRIMARY KEY (`id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS `hardcore_challenge_progress` (
  `guid` int unsigned NOT NULL,
  `challenge_id` int unsigned NOT NULL,
  `progress` int unsigned NOT NULL DEFAULT 0,
  `target_count` int unsigned NOT NULL,
  `claimed` tinyint unsigned NOT NULL DEFAULT 0,
  PRIMARY KEY (`guid`, `challenge_id`),
  KEY `challenge_id` (`challenge_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

INSERT INTO `hardcore_challenges`
  (`id`, `name`, `description`, `type`, `creature_entry`, `target_count`, `reward_money`, `enabled`)
VALUES
  (1, 'Первая охота', 'Убейте 25 существ', 1, 0, 25, 50000, 1),
  (2, 'Путь ветерана', 'Достигните 10-го уровня', 2, 0, 10, 100000, 1),
  (3, 'Опытный охотник', 'Убейте 100 существ', 1, 0, 100, 250000, 1)
ON DUPLICATE KEY UPDATE
  `name` = VALUES(`name`),
  `description` = VALUES(`description`),
  `type` = VALUES(`type`),
  `creature_entry` = VALUES(`creature_entry`),
  `target_count` = VALUES(`target_count`),
  `reward_money` = VALUES(`reward_money`),
  `enabled` = VALUES(`enabled`);
