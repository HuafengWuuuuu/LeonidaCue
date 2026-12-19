"""Simplified Chinese display labels only. Keep original station and program keys for lookups."""
import re

# Native 1.0.2.1 text key and display text without the original font markup.
# For two English-only names, use the Chinese station ID from the translation
# kit (VCRR) and the game's own place name (La Perle). Snapmatic has no live entries.
NAMES = {
    'Afrobank FM': (0xf3992334, '非洲乐行FM'),
    'Back Country Radio': (0xf2082835, '乡村民谣电台'),
    'Circoloco Records Radio': (0xe3d4f136, 'Circoloco Records电台'),
    'Cocoteo FM': (0xa9a65866, '高傲FM'),
    'Dirty South Classics': (0xcbc02b72, '脏南经典'),
    'Emotion 98.3': (0x6c585bec, '情感98.3'),
    'Flash FM': (0x89290e4e, '闪电FM'),
    'Gloriana Blues Radio': (0xbd3ee99f, '葛洛丽亚纳蓝调电台'),
    'Honey FM': (0xbd4f1e73, '大宝贝FM'),
    'Kaleidoscope FM': (0xef31c3e4, '万花筒FM'),
    'Leonida Jazz Radio': (0x0d1d1def, '雷奥奈达爵士电台'),
    'Radio La Ola': (0x1e46dd6f, '热浪电台'),
    'Radio On-U': (0x2d31ab60, '皆您电台'),
    'Stockyard FM': (0xcbecb4f9, '大围栏FM'),
    'Symphony FM': (0x52d5c2c4, '交响乐FM'),
    'The Chamber 106.6': (0x5869fb39, '步室106.6'),
    'The Sniper of La Perle': (0x01d91b6e, '珍珠区狙击手'),
    'The Vault Radio': (0x0d9287a4, '藏金窟电台'),
    'The Wipe Talk Radio': (0xcbca9aa8, '卸妆'),
    'V-Rock': (0xc93a6878, 'V摇滚'),
    'Vice City FM': (0xf7aa5da0, '罪恶城FM'),
    'Vice City Rap Radio': (0xa7e557a1, '罪恶城说唱电台'),
    'WKTT Talk Radio': (0x8aa15692, '洞若观火'),
    'Worldwide FM': (0xacbc6409, '全球FM'),
    'Drunk Kings': (0x4229204a, '国王饮酒游戏'),
    'Final Act': (0xf6c0ce08, '终结之篇'),
    'Fuck Marry Murder': (0x52f89b7a, '操、婚、杀'),
    'The Safe Trap': (0xe7c61ca5, '安全陷阱'),
    'Vice City True Stories': (0x167d345f, '罪恶城真实故事'),
    'Snapmatic': (0x05d93905, 'Snapmatic'),
}


def radio_label(source):
    key = source.strip()
    if key in NAMES:
        return NAMES[key][1]
    if not key or re.search('[a-zA-Z]', key):
        return '电台'
    return key
