// Generated from data/SKSE/Plugins/SkyrimWarband/classes.json. Do not edit by hand: change the JSON,
// regenerate with tools/gen_class_rules_default.py. tests/ClassTests.cpp fails when the two drift apart.
R"JSON({
  "_comment": "0.3.3 member sheet: class inference rules. A line scores its trained skill, plus up to perkBonus more for perks owned in its tree (perks only add, they never subtract: a young follower with no perks is still judged on her skills). Systems and lines are open: add a node here and the algorithm picks it up, no rebuild. Skills use the keys oneHanded twoHanded archery block smithing heavyArmor lightArmor pickpocket lockpicking sneak alchemy speech alteration conjuration destruction illusion restoration enchanting. Branch evidence: tree:<skill> = perks owned in that skill tree, perkTag:<tag>[@<skill>] = owned perks carrying a tag (optionally only inside one tree), spellTag:<tag> = known spells carrying a tag. Class names live in lang/<code>/ui.json as class.<id>.",
  "params": {
    "minSkill": 25,
    "enterSystem": 0.10,
    "enterLine": 0.18,
    "margin": 0.15,
    "perkMargin": 0.15,
    "perkSaturation": 0.5,
    "perkBonus": 0.2,
    "branchMinEvidence": 3,
    "branchRatio": 1.6,
    "branchShare": 0.5,
    "supportMin": 50,
    "supportLead": 20,
    "hysteresis": 0.03
  },
  "systems": ["warrior", "mage", "rogue", "artisan", "social"],
  "lines": [
    { "id": "oneHanded", "system": "warrior", "skills": { "oneHanded": 1.0 },
      "branches": [
        { "id": "swordShield", "evidence": ["tree:block", "tree:heavyArmor"] },
        { "id": "dualWield", "evidence": ["perkTag:dualWield"] }
      ] },
    { "id": "twoHanded", "system": "warrior", "skills": { "twoHanded": 1.0 } },
    { "id": "archery", "system": "warrior", "skills": { "archery": 1.0 } },
    { "id": "guardian", "system": "warrior", "skills": { "heavyArmor": 0.5, "block": 0.5 } },

    { "id": "conjuration", "system": "mage", "skills": { "conjuration": 1.0 },
      "branches": [
        { "id": "necromancer", "evidence": ["perkTag:necro@conjuration", "spellTag:necro"] },
        { "id": "daedraSummoner", "evidence": ["perkTag:daedra@conjuration", "spellTag:daedra"] }
      ] },
    { "id": "illusion", "system": "mage", "skills": { "illusion": 1.0 } },
    { "id": "destruction", "system": "mage", "skills": { "destruction": 1.0 },
      "branches": [
        { "id": "fire", "evidence": ["perkTag:fire@destruction", "spellTag:fire"] },
        { "id": "frost", "evidence": ["perkTag:frost@destruction", "spellTag:frost"] },
        { "id": "shock", "evidence": ["perkTag:shock@destruction", "spellTag:shock"] }
      ] },
    { "id": "alteration", "system": "mage", "skills": { "alteration": 1.0 } },
    { "id": "restoration", "system": "mage", "skills": { "restoration": 1.0 },
      "branches": [
        { "id": "healer", "evidence": ["perkTag:heal@restoration", "spellTag:heal"] },
        { "id": "cleric", "evidence": ["perkTag:ward@restoration", "spellTag:undeadHunt"] }
      ] },

    { "id": "assassin", "system": "rogue", "skills": { "sneak": 0.5, "lightArmor": 0.25, "oneHanded": 0.25 } },
    { "id": "ranger", "system": "rogue", "skills": { "sneak": 0.5, "archery": 0.5 } },
    { "id": "thief", "system": "rogue", "skills": { "lockpicking": 0.4, "pickpocket": 0.4, "sneak": 0.2 } },

    { "id": "smithing", "system": "artisan", "skills": { "smithing": 1.0 }, "support": true },
    { "id": "alchemy", "system": "artisan", "skills": { "alchemy": 1.0 }, "support": true },
    { "id": "enchanting", "system": "artisan", "skills": { "enchanting": 1.0 }, "support": true },

    { "id": "speech", "system": "social", "skills": { "speech": 1.0 }, "support": true }
  ],
  "hybrids": [
    { "of": ["oneHanded", "archery"], "id": "hunter" },
    { "of": ["oneHanded", "guardian"], "id": "swordShield" },
    { "of": ["twoHanded", "guardian"], "id": "heavyWarrior" },
    { "of": ["oneHanded", "twoHanded"], "id": "gladiator" },
    { "of": ["oneHanded", "restoration"], "id": "paladin" },
    { "of": ["twoHanded", "restoration"], "id": "paladin" },
    { "of": ["guardian", "restoration"], "id": "paladin" },
    { "of": ["warrior", "mage"], "id": "spellsword" },
    { "of": ["rogue", "mage"], "id": "arcaneRogue" }
  ],
  "tops": [
    { "id": "archmage", "system": "mage", "minLines": 4, "minScore": 0.5, "maxSpread": 0.25 },
    { "id": "arcanist", "system": "mage", "minLines": 3, "minScore": 0.5, "maxSpread": 0.25 },
    { "id": "warMaster", "system": "warrior", "minLines": 3, "minScore": 0.5, "maxSpread": 0.25 },
    { "id": "masterThief", "system": "rogue", "minLines": 3, "minScore": 0.5, "maxSpread": 0.25 },
    { "id": "polymath", "systems": ["warrior", "mage", "rogue"], "minScore": 0.5, "maxSpread": 0.25 }
  ],
  "perkTags": [
    { "tag": "dualWield", "editorId": ["DualFlurry", "DualSavagery"], "keywords": ["dual flurry", "dual savagery", "dual wield", "双持"] },
    { "tag": "fire", "editorId": ["Flames", "Fire"], "keywords": ["flame", "fire", "burn", "火焰", "烈焰", "烧"] },
    { "tag": "frost", "editorId": ["Frost", "Freeze", "Ice"], "keywords": ["frost", "freez", "ice", "cold", "寒霜", "冰", "冻"] },
    { "tag": "shock", "editorId": ["Shock", "Lightning", "Spark"], "keywords": ["shock", "lightning", "electr", "闪电", "雷", "电击"] },
    { "tag": "heal", "editorId": ["Respite", "Regeneration", "Recovery"], "keywords": ["heal", "respite", "regenerat", "recover", "治疗", "治愈", "喘息", "再生"] },
    { "tag": "ward", "editorId": ["Ward"], "keywords": ["ward", "守护", "结界", "防护"] },
    { "tag": "necro", "editorId": ["Necro", "Reanimat", "Zombie"], "keywords": ["necro", "reanimat", "zombie", "undead", "亡灵", "死灵", "僵尸", "复活"] },
    { "tag": "daedra", "editorId": ["Daedra", "Atronach", "Dremora"], "keywords": ["daedra", "atronach", "dremora", "oblivion", "魔族", "异界", "元素"] }
  ]
}
)JSON"
