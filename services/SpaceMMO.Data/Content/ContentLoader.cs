using System.Text.Json;
using System.Text.Json.Serialization;
using Microsoft.EntityFrameworkCore;
using SpaceMMO.Data.Entities;
using SpaceMMO.Domain.Content;
using SpaceMMO.Domain.Economy;

namespace SpaceMMO.Data.Content;

/// <summary>
/// Reads authored content from <c>data/</c> and applies it to the database.
/// </summary>
/// <remarks>
/// <para>
/// <strong>Validated before anything is written.</strong> Content is applied as a unit, so a typo
/// in one recipe cannot leave the database half-updated with the rest.
/// </para>
/// <para>
/// <strong>Idempotent.</strong> Definitions are upserted by key, so running this at every startup
/// converges on the files rather than accumulating duplicates. That is what makes a balance change
/// a data edit and a restart rather than a deploy.
/// </para>
/// <para>
/// Content is never deleted, only added, updated or retired. An item definition that vanished from
/// the files would still be referenced by player inventories, and removing it would orphan real
/// possessions. So a station, recipe, quest or item the pack stops naming is marked retired instead
/// (task 188): nothing new starts from it, and everything already referring to it stays valid.
/// Deposits are the exception, and are removed, because nothing refers to one but its own pools.
/// </para>
/// </remarks>
public sealed class ContentLoader(SpaceMmoDbContext database)
{
    private static readonly JsonSerializerOptions JsonOptions = new()
    {
        PropertyNameCaseInsensitive = true,
        ReadCommentHandling = JsonCommentHandling.Skip,
        AllowTrailingCommas = true,
        Converters = { new JsonStringEnumConverter() },
    };

    private readonly SpaceMmoDbContext _database =
        database ?? throw new ArgumentNullException(nameof(database));

    /// <summary>
    /// Reads every <c>*.json</c> under a content directory into one pack.
    /// </summary>
    /// <remarks>
    /// Files are merged rather than replacing one another, so content can be split by theme —
    /// <c>data/quests/main-story.json</c> alongside <c>data/quests/careers.json</c> — without the
    /// loader needing to know the layout. Files are read in sorted order so a duplicate key always
    /// produces the same validation error regardless of filesystem enumeration order.
    /// </remarks>
    /// <exception cref="DirectoryNotFoundException">If the content root does not exist.</exception>
    public static async Task<ContentPack> ReadAsync(
        string contentRoot, CancellationToken cancellationToken = default)
    {
        if (!Directory.Exists(contentRoot))
        {
            throw new DirectoryNotFoundException($"Content root '{contentRoot}' does not exist.");
        }

        ContentPack pack = ContentPack.Empty;

        foreach (string path in Directory
            .EnumerateFiles(contentRoot, "*.json", SearchOption.AllDirectories)
            .OrderBy(p => p, StringComparer.Ordinal))
        {
            await using FileStream stream = File.OpenRead(path);

            ContentFile? file;

            try
            {
                file = await JsonSerializer.DeserializeAsync<ContentFile>(
                    stream, JsonOptions, cancellationToken);
            }
            catch (JsonException error)
            {
                // Without the path, a malformed file in a directory of twenty is a scavenger hunt.
                throw new InvalidOperationException($"Could not parse '{path}': {error.Message}", error);
            }

            if (file is null)
            {
                continue;
            }

            // One system, one set of PvP rules. Two files each authoring them would leave whichever
            // was read first in force, silently (task 104).
            if (file.FactionSpace is not null && pack.FactionSpace is not null)
            {
                throw new InvalidOperationException(
                    $"'{path}' authors factionSpace, which an earlier file already authors.");
            }

            pack = pack.Concat(new ContentPack(
                file.Skills ?? [],
                file.Items ?? [],
                file.Recipes ?? [],
                file.Quests ?? [],
                file.Systems ?? [],
                file.Bodies ?? [],
                file.Stations ?? [],
                file.ResourceNodes ?? [])
            {
                FactionSpace = file.FactionSpace,
                Creatures = file.Creatures ?? [],
                CreatureZones = file.CreatureZones ?? [],
                WeaponTrees = file.WeaponTrees ?? [],
            });
        }

        return pack;
    }

    /// <summary>
    /// Validates a pack and applies it, in one transaction.
    /// </summary>
    /// <exception cref="InvalidOperationException">If the content has any validation errors.</exception>
    public async Task ApplyAsync(ContentPack pack, CancellationToken cancellationToken = default)
    {
        ArgumentNullException.ThrowIfNull(pack);

        // Before the transaction, not inside it: there is no point opening one to immediately
        // roll it back, and the error message is what the caller actually needs.
        ContentValidator.ValidateOrThrow(pack);

        await using var transaction =
            await _database.Database.BeginTransactionAsync(cancellationToken);

        Dictionary<string, int> skillIds = await UpsertSkillsAsync(pack, cancellationToken);
        await UpsertWeaponTreesAsync(pack, skillIds, cancellationToken);
        Dictionary<string, int> itemIds = await UpsertItemsAsync(pack, skillIds, cancellationToken);

        // Universe before the rest only because stations reference bodies reference systems.
        // Nothing else depends on it — a character's home body is resolved by key at creation.
        Dictionary<string, int> systemIds = await UpsertSystemsAsync(pack, cancellationToken);
        Dictionary<string, int> bodyIds = await UpsertBodiesAsync(pack, systemIds, cancellationToken);
        await ApplyFactionSpaceAsync(pack, bodyIds, cancellationToken);

        await UpsertStationsAsync(pack, systemIds, bodyIds, cancellationToken);
        await UpsertResourceNodesAsync(pack, systemIds, bodyIds, itemIds, skillIds, cancellationToken);
        await UpsertCreaturesAsync(pack, bodyIds, cancellationToken);
        await UpsertRecipesAsync(pack, skillIds, itemIds, cancellationToken);
        await UpsertQuestsAsync(pack, skillIds, cancellationToken);

        await transaction.CommitAsync(cancellationToken);
    }

    /// <summary>Reads a content directory and applies it.</summary>
    public async Task LoadAsync(string contentRoot, CancellationToken cancellationToken = default)
    {
        ContentPack pack = await ReadAsync(contentRoot, cancellationToken);
        await ApplyAsync(pack, cancellationToken);
    }

    private async Task<Dictionary<string, int>> UpsertSkillsAsync(
        ContentPack pack, CancellationToken cancellationToken)
    {
        Dictionary<string, Skill> existing = await _database.Skills
            .ToDictionaryAsync(s => s.Key, StringComparer.Ordinal, cancellationToken);

        foreach (SkillContent content in pack.Skills)
        {
            if (!existing.TryGetValue(content.Key, out Skill? skill))
            {
                skill = new Skill
                {
                    Key = content.Key,
                    Name = content.Name,
                    Category = content.Category,
                };

                _database.Skills.Add(skill);
                existing[content.Key] = skill;
            }

            skill.Name = content.Name;
            skill.Category = content.Category;

            // Assigned, so a skill that stops being a weapon's in content stops being one here (task 194).
            skill.WeaponFamily = content.Weapon?.Family;
            skill.WeaponType = content.Weapon?.Type;
            skill.WeaponMount = content.Weapon?.Mount;
            skill.XpPerHundredDamage = content.Weapon?.XpPerHundredDamage;
            skill.XpPerHundredStaminaSpent = content.Pool?.XpPerHundredSpent;
        }

        await _database.SaveChangesAsync(cancellationToken);

        return existing.ToDictionary(e => e.Key, e => e.Value.Id, StringComparer.Ordinal);
    }

    /// <summary>
    /// Writes weapons' trees (task 231). A node the pack stops naming is removed, not retired, and off everyone who had
    /// it: points spent are counted from the nodes taken, so theirs comes back to spend again.
    /// </summary>
    private async Task UpsertWeaponTreesAsync(
        ContentPack pack, Dictionary<string, int> skillIds, CancellationToken cancellationToken)
    {
        // A pack without trees is one that does not author them, as with creatures; not one that takes them all away.
        if (pack.WeaponTrees.Count == 0)
        {
            return;
        }

        Dictionary<(int SkillId, string Key), WeaponTreeNode> existing = await _database.WeaponTreeNodes
            .ToDictionaryAsync(n => (n.SkillId, n.Key), cancellationToken);

        var authored = new HashSet<(int SkillId, string Key)>();

        foreach (WeaponTreesContent weapon in pack.WeaponTrees)
        {
            int skillId = skillIds[weapon.Skill];
            int ordinal = 0;

            foreach (WeaponTreeContent tree in weapon.Trees)
            {
                foreach (WeaponNodeContent content in tree.Nodes)
                {
                    authored.Add((skillId, content.Key));

                    if (!existing.TryGetValue((skillId, content.Key), out WeaponTreeNode? node))
                    {
                        node = new WeaponTreeNode
                        {
                            SkillId = skillId,
                            Key = content.Key,
                            Name = content.Name,
                            TreeKey = tree.Key,
                            TreeName = tree.Name,
                            TreeTheme = tree.Theme,
                            Effect = content.Effect,
                        };

                        _database.WeaponTreeNodes.Add(node);
                    }

                    node.Name = content.Name;
                    node.TreeKey = tree.Key;
                    node.TreeName = tree.Name;
                    node.TreeTheme = tree.Theme;
                    node.Kind = content.Kind;
                    node.Upgrades = content.Upgrades;
                    node.CooldownSeconds = content.CooldownSeconds;
                    node.Effect = content.Effect;
                    node.Ordinal = ordinal++;
                }
            }
        }

        WeaponTreeNode[] dropped = [.. existing.Where(e => !authored.Contains(e.Key)).Select(e => e.Value)];
        int[] droppedIds = [.. dropped.Select(n => n.Id)];

        await _database.CharacterWeaponNodes
            .Where(t => droppedIds.Contains(t.WeaponTreeNodeId))
            .ExecuteDeleteAsync(cancellationToken);

        _database.WeaponTreeNodes.RemoveRange(dropped);

        await _database.SaveChangesAsync(cancellationToken);
    }

    /// <summary>
    /// Puts the authored faction space on the system its capital is in (task 194), so the API can judge an
    /// attack without reading the content files.
    /// </summary>
    /// <remarks>Cleared from every other system, so moving the capital in content moves it here.</remarks>
    private async Task ApplyFactionSpaceAsync(
        ContentPack pack, Dictionary<string, int> bodyIds, CancellationToken cancellationToken)
    {
        FactionSpaceContent? content = pack.FactionSpace;

        int? capitalBodyId = content is not null && bodyIds.TryGetValue(content.Capital, out int id) ? id : null;

        int? capitalSystemId = capitalBodyId is int bodyId
            ? await _database.Bodies
                .Where(b => b.Id == bodyId)
                .Select(b => (int?)b.StarSystemId)
                .SingleAsync(cancellationToken)
            : null;

        foreach (StarSystem system in await _database.StarSystems.ToListAsync(cancellationToken))
        {
            FactionSpaceContent? here = system.Id == capitalSystemId ? content : null;

            system.FactionCapitalBodyId = here is null ? null : capitalBodyId;
            system.FactionSafeRadiusKm = here?.SafeRadiusKm;
            system.FactionContestedRadiusKm = here?.ContestedRadiusKm;
            system.FactionADirectionX = here?.FactionADirection[0];
            system.FactionADirectionY = here?.FactionADirection[1];
            system.FactionADirectionZ = here?.FactionADirection[2];
            system.FactionRetaliationSeconds = here?.RetaliationSeconds;
        }

        await _database.SaveChangesAsync(cancellationToken);
    }

    private async Task<Dictionary<string, int>> UpsertItemsAsync(
        ContentPack pack, Dictionary<string, int> skillIds, CancellationToken cancellationToken)
    {
        Dictionary<string, ItemDef> existing = await _database.ItemDefs
            .ToDictionaryAsync(i => i.Key, StringComparer.Ordinal, cancellationToken);

        // Content authors in whole credits, the database stores minor units. Converting in one place
        // is what stops a hundredfold error from reaching a price.
        static Credits? FactionPriceOf(ItemContent content) =>
            content.FactionBuyPrice is long whole ? Credits.FromWholeCredits(whole) : null;

        foreach (ItemContent content in pack.Items)
        {
            if (existing.TryGetValue(content.Key, out ItemDef? item))
            {
                item.Name = content.Name;
                item.Category = content.Category;
                item.VolumeM3 = content.VolumeM3;

                // Assigned rather than merged, like the faction price above and for the same reason:
                // taking a hold off a hull in content has to actually take it off.
                item.HoldCapacityM3 = content.HoldCapacityM3;

                // Assigned rather than merged, so removing a price from content actually removes it.
                // A one-way update would leave a standing bid running on an item somebody had
                // deliberately delisted, with nothing in the file to explain why.
                item.FactionBuyPrice = FactionPriceOf(content);

                // Assigned, so taking an item out of a family in content takes it out.
                item.Family = content.Family;

                // Assigned, like the rest. Only a raw material's style lives here, and its stacks
                // carry none of their own, so changing it re-styles every stack with nothing to move.
                item.Style = content.Style;

                // Assigned like the rest, so a tool's slot follows its content (task 193).
                item.EquipsAs = content.EquipsAs;
                AssignWeapon(item, content, skillIds);
                continue;
            }

            var created = new ItemDef
            {
                Key = content.Key,
                Name = content.Name,
                Category = content.Category,
                VolumeM3 = content.VolumeM3,
                HoldCapacityM3 = content.HoldCapacityM3,
                FactionBuyPrice = FactionPriceOf(content),
                Family = content.Family,
                Style = content.Style,
                EquipsAs = content.EquipsAs,
            };

            AssignWeapon(created, content, skillIds);

            _database.ItemDefs.Add(created);
            existing[content.Key] = created;
        }

        ApplyRetirement(existing.Values, pack.Items.Select(i => i.Key));

        await _database.SaveChangesAsync(cancellationToken);

        return existing.ToDictionary(e => e.Key, e => e.Value.Id, StringComparer.Ordinal);
    }

    /// <summary>A weapon's numbers and skill, or none for anything else (task 194). Assigned, like the rest.</summary>
    private static void AssignWeapon(ItemDef item, ItemContent content, Dictionary<string, int> skillIds)
    {
        WeaponContent? weapon = content.Weapon;

        item.WeaponSkillId = weapon is null ? null : skillIds[weapon.Skill];
        item.WeaponDamage = weapon?.Damage;
        item.WeaponCooldownMs = weapon?.CooldownMs;
        item.WeaponRangeMetres = weapon?.RangeMetres;

        WeaponHeatContent? heat = weapon?.Heat;

        item.WeaponHeatPerShot = heat?.PerShot;
        item.WeaponHeatDrainPerSecond = heat?.DrainPerSecond;
        item.WeaponHeatDrainDelayMs = heat?.DrainDelayMs;
        item.WeaponOverheatMs = heat?.OverheatMs;
        item.WeaponHeatRestartAt = heat?.RestartAt;

        WeaponHeavyContent? heavy = weapon?.Heavy;

        item.WeaponHeavyChargeMs = heavy?.ChargeMs;
        item.WeaponHeavyDamagePercent = heavy?.DamagePercent;
        item.WeaponHeavyHeat = heavy?.Heat;
        item.WeaponHeavyPierces = heavy?.Pierces;
    }

    private async Task UpsertRecipesAsync(
        ContentPack pack,
        Dictionary<string, int> skillIds,
        Dictionary<string, int> itemIds,
        CancellationToken cancellationToken)
    {
        Dictionary<string, Recipe> existing = await _database.Recipes
            .ToDictionaryAsync(r => r.Key, StringComparer.Ordinal, cancellationToken);

        foreach (RecipeContent content in pack.Recipes)
        {
            if (!existing.TryGetValue(content.Key, out Recipe? recipe))
            {
                recipe = new Recipe { Key = content.Key };
                _database.Recipes.Add(recipe);
                existing[content.Key] = recipe;
            }

            recipe.OutputItemDefId = itemIds[content.Output];
            recipe.OutputQuantity = content.OutputQuantity;
            recipe.SkillId = skillIds[content.Skill];
            recipe.RequiredLevel = content.RequiredLevel;
            recipe.JobSeconds = content.JobSeconds;
            recipe.XpPerRun = content.XpPerRun;
            recipe.RequiredToolItemDefId =
                content.RequiredTool is string tool ? itemIds[tool] : null;
            recipe.MainInputItemDefId =
                content.MainInput is string main ? itemIds[main] : null;
        }

        ApplyRetirement(existing.Values, pack.Recipes.Select(r => r.Key));

        await _database.SaveChangesAsync(cancellationToken);

        // Inputs are replaced wholesale rather than diffed. They are keyed by (recipe, item), so a
        // rebalance that drops an ingredient would otherwise leave the old row behind and quietly
        // keep charging players for a material the recipe no longer needs.
        foreach (RecipeContent content in pack.Recipes)
        {
            Recipe recipe = existing[content.Key];

            List<RecipeInput> current = await _database.RecipeInputs
                .Where(i => i.RecipeId == recipe.Id)
                .ToListAsync(cancellationToken);

            _database.RecipeInputs.RemoveRange(current);
            await _database.SaveChangesAsync(cancellationToken);

            foreach (RecipeInputContent input in content.Inputs)
            {
                _database.RecipeInputs.Add(new RecipeInput
                {
                    RecipeId = recipe.Id,
                    ItemDefId = itemIds[input.Item],
                    Quantity = input.Quantity,
                });
            }
        }

        await _database.SaveChangesAsync(cancellationToken);
    }

    private async Task UpsertQuestsAsync(
        ContentPack pack, Dictionary<string, int> skillIds, CancellationToken cancellationToken)
    {
        Dictionary<string, QuestDef> existing = await _database.QuestDefs
            .ToDictionaryAsync(q => q.Key, StringComparer.Ordinal, cancellationToken);

        // Two passes, because a quest's prerequisite may appear later in the file than the quest
        // that needs it, and its row has no id until it is saved.
        foreach (QuestContent content in pack.Quests)
        {
            if (!existing.TryGetValue(content.Key, out QuestDef? quest))
            {
                quest = new QuestDef { Key = content.Key, Name = content.Name };
                _database.QuestDefs.Add(quest);
                existing[content.Key] = quest;
            }

            quest.Name = content.Name;
            quest.Kind = content.Kind;
            quest.RewardCredits = Credits.FromWholeCredits(content.RewardCredits);
            quest.RewardSkillId = content.RewardSkill is string skill ? skillIds[skill] : null;
            quest.RewardXp = content.RewardXp;
            quest.CooldownSeconds = content.CooldownSeconds;

            // Resolved here rather than at the record, so "the content did not say" is turned into
            // a value in exactly one place.
            quest.RequiresTurnIn = content.TurnInRequired;

        }

        ApplyRetirement(existing.Values, pack.Quests.Select(q => q.Key));

        await _database.SaveChangesAsync(cancellationToken);

        foreach (QuestContent content in pack.Quests)
        {
            existing[content.Key].PrerequisiteQuestDefId =
                content.Prerequisite is string prerequisite ? existing[prerequisite].Id : null;
        }

        await _database.SaveChangesAsync(cancellationToken);

        // Steps are replaced wholesale for the same reason recipe inputs are: they are keyed by
        // (quest, ordinal), and shortening a quest would strand the removed tail.
        foreach (QuestContent content in pack.Quests)
        {
            QuestDef quest = existing[content.Key];

            List<QuestStep> current = await _database.QuestSteps
                .Where(s => s.QuestDefId == quest.Id)
                .ToListAsync(cancellationToken);

            _database.QuestSteps.RemoveRange(current);
            await _database.SaveChangesAsync(cancellationToken);

            foreach (QuestStepContent step in content.Steps)
            {
                _database.QuestSteps.Add(new QuestStep
                {
                    QuestDefId = quest.Id,
                    Ordinal = step.Ordinal,
                    Description = step.Description,
                    ObjectiveType = step.Objective,
                    // One key column for both, with the flag saying which it is: the validator has
                    // already refused a step that names both or neither (task 186).
                    TargetKey = step.TargetFamily ?? step.Target!,
                    TargetIsFamily = step.TargetFamily is not null,
                    Quantity = step.Quantity,
                });
            }
        }

        await _database.SaveChangesAsync(cancellationToken);
    }

    private async Task<Dictionary<string, int>> UpsertSystemsAsync(
        ContentPack pack, CancellationToken cancellationToken)
    {
        Dictionary<string, StarSystem> existing = await _database.StarSystems
            .ToDictionaryAsync(s => s.Key, StringComparer.Ordinal, cancellationToken);

        foreach (StarSystemContent content in pack.Systems)
        {
            if (existing.TryGetValue(content.Key, out StarSystem? system))
            {
                system.Name = content.Name;
                system.GalaxyX = content.GalaxyX;
                system.GalaxyY = content.GalaxyY;
                system.GalaxyZ = content.GalaxyZ;
                system.SecurityLevel = content.SecurityLevel;

                // Seed is deliberately not updated. Generation is a pure function of it
                // (ADR-0002), so changing the seed of a system players have already built in
                // would regenerate a different system underneath them.
                continue;
            }

            _database.StarSystems.Add(new StarSystem
            {
                Key = content.Key,
                Name = content.Name,
                GalaxyX = content.GalaxyX,
                GalaxyY = content.GalaxyY,
                GalaxyZ = content.GalaxyZ,
                Seed = content.Seed,
                GeneratorVersion = 1,
                SecurityLevel = content.SecurityLevel,
            });
        }

        await _database.SaveChangesAsync(cancellationToken);

        return await _database.StarSystems
            .ToDictionaryAsync(s => s.Key, s => s.Id, StringComparer.Ordinal, cancellationToken);
    }

    /// <summary>
    /// Copies an authored palette onto a body, or clears it when the content has none.
    /// </summary>
    /// <remarks>
    /// Cleared rather than left alone, because seeding is how content is corrected: deleting an
    /// appearance from the JSON has to remove it from the database, or a palette somebody took out
    /// on purpose would live on in every environment that had already seeded it.
    /// </remarks>
    private static void ApplyAppearance(Body body, BodyAppearanceContent? appearance)
    {
        body.LowColour = appearance?.LowColour;
        body.HighColour = appearance?.HighColour;
        body.RockColour = appearance?.RockColour;
        body.HeightFrom = appearance?.HeightFrom;
        body.HeightTo = appearance?.HeightTo;
        body.SlopeFrom = appearance?.SlopeFrom;
        body.SlopeTo = appearance?.SlopeTo;
    }

    /// <summary>Copies an authored terrain shape onto a body, or clears it. See ApplyAppearance.</summary>
    private static void ApplyTerrain(Body body, BodyTerrainContent? terrain)
    {
        body.TerrainSeed = terrain?.Seed;
        body.MaxElevationKm = terrain?.MaxElevationKm;
        body.BaseFrequency = terrain?.BaseFrequency;
    }

    private async Task<Dictionary<string, int>> UpsertBodiesAsync(
        ContentPack pack,
        Dictionary<string, int> systemIds,
        CancellationToken cancellationToken)
    {
        Dictionary<string, Body> existing = await _database.Bodies
            .ToDictionaryAsync(b => b.Key, StringComparer.Ordinal, cancellationToken);

        foreach (BodyContent content in pack.Bodies)
        {
            int systemId = systemIds[content.System];

            if (existing.TryGetValue(content.Key, out Body? body))
            {
                body.Name = content.Name;
                body.StarSystemId = systemId;
                body.Kind = content.Kind;
                body.SecurityLevel = content.SecurityLevel;
                body.RadiusKm = content.RadiusKm;

                ApplyBodyPosition(body, content);
                ApplyAppearance(body, content.Appearance);
                ApplyTerrain(body, content.Terrain);

                continue;
            }

            var added = new Body
            {
                Key = content.Key,
                Name = content.Name,
                StarSystemId = systemId,
                Kind = content.Kind,
                SecurityLevel = content.SecurityLevel,
                RadiusKm = content.RadiusKm,
            };

            ApplyBodyPosition(added, content);
            ApplyAppearance(added, content.Appearance);
            ApplyTerrain(added, content.Terrain);

            _database.Bodies.Add(added);
        }

        await _database.SaveChangesAsync(cancellationToken);

        return await _database.Bodies
            .ToDictionaryAsync(b => b.Key, b => b.Id, StringComparer.Ordinal, cancellationToken);
    }

    private async Task UpsertStationsAsync(
        ContentPack pack,
        Dictionary<string, int> systemIds,
        Dictionary<string, int> bodyIds,
        CancellationToken cancellationToken)
    {
        Dictionary<string, Station> existing = await _database.Stations
            .ToDictionaryAsync(s => s.Key, StringComparer.Ordinal, cancellationToken);

        foreach (StationContent content in pack.Stations)
        {
            int systemId = systemIds[content.System];

            // Null body is legitimate: a deep-space station orbits nothing.
            int? bodyId = content.Body is null ? null : bodyIds[content.Body];

            if (existing.TryGetValue(content.Key, out Station? station))
            {
                station.Name = content.Name;
                station.StarSystemId = systemId;
                station.BodyId = bodyId;
                station.Kind = content.Kind;

                ApplyPosition(station, content);

                continue;
            }

            var created = new Station
            {
                Key = content.Key,
                Name = content.Name,
                StarSystemId = systemId,
                BodyId = bodyId,
                Kind = content.Kind,
            };

            ApplyPosition(created, content);

            _database.Stations.Add(created);
        }

        ApplyRetirement(existing.Values, pack.Stations.Select(s => s.Key));

        await _database.SaveChangesAsync(cancellationToken);
    }

    /// <summary>
    /// Retires what the pack no longer names and brings back what it names again (task 188).
    /// </summary>
    /// <remarks>
    /// <para>
    /// <strong>Retired, not deleted</strong>, because players' things hang off every one of these:
    /// hangars off a station, jobs off a recipe, journals off a quest, stacks off an item. A station
    /// cut out of <c>origin.json</c> by the authoring panel used to come back on the next sign-in,
    /// served from the database as if nothing had happened.
    /// </para>
    /// <para>
    /// <strong>Only when the pack authors that kind at all</strong>, as with deposits: a pack that
    /// says nothing about stations is not a pack that says there are none, and the content tests load
    /// packs of one kind at a time.
    /// </para>
    /// <para>
    /// The first retirement's time is kept, so the column says when content stopped naming a row,
    /// not when it was last seeded.
    /// </para>
    /// </remarks>
    private static void ApplyRetirement<T>(IEnumerable<T> rows, IEnumerable<string> authoredKeys)
        where T : IRetirableContent
    {
        var authored = authoredKeys.ToHashSet(StringComparer.Ordinal);

        if (authored.Count == 0)
        {
            return;
        }

        DateTimeOffset now = DateTimeOffset.UtcNow;

        foreach (T row in rows)
        {
            row.RetiredAt = authored.Contains(row.Key) ? null : row.RetiredAt ?? now;
        }
    }

    /// <summary>
    /// Copies the body's system position, or clears it when content no longer authors one.
    /// </summary>
    /// <remarks>
    /// Cleared on a reload rather than left behind, for the same reason a station's is: a body moved
    /// back to "unplaced" in content would otherwise keep the position it used to have, and the
    /// client would go on drawing a planet nobody authors any more.
    /// </remarks>
    private static void ApplyBodyPosition(Body body, BodyContent content)
    {
        body.SystemX = content.SystemPosition is { Length: 3 } p ? p[0] : null;
        body.SystemY = content.SystemPosition is { Length: 3 } p2 ? p2[1] : null;
        body.SystemZ = content.SystemPosition is { Length: 3 } p3 ? p3[2] : null;

        // The same for where its new characters start (task 145): cleared when content stops saying.
        body.StartX = content.StartDirection is { Length: 3 } s ? s[0] : null;
        body.StartY = content.StartDirection is { Length: 3 } s2 ? s2[1] : null;
        body.StartZ = content.StartDirection is { Length: 3 } s3 ? s3[2] : null;
    }

    /// <summary>
    /// Copies whichever position the content authored, and clears the other.
    /// </summary>
    /// <remarks>
    /// Clearing matters on a reload. Moving a station from a body into deep space would otherwise
    /// leave the old direction behind alongside the new system position, and a row carrying both
    /// is exactly what the validator refuses to let content say — reachable only by editing a
    /// station that already existed, which is the case nobody tests by hand.
    /// </remarks>
    private static void ApplyPosition(Station station, StationContent content)
    {
        station.DirectionX = content.Direction is { Length: 3 } d ? d[0] : null;
        station.DirectionY = content.Direction is { Length: 3 } d2 ? d2[1] : null;
        station.DirectionZ = content.Direction is { Length: 3 } d3 ? d3[2] : null;

        station.SystemX = content.SystemPosition is { Length: 3 } s ? s[0] : null;
        station.SystemY = content.SystemPosition is { Length: 3 } s2 ? s2[1] : null;
        station.SystemZ = content.SystemPosition is { Length: 3 } s3 ? s3[2] : null;

        station.DockingRangeKilometres = content.DockingRangeKm;

        // Cleared with the rest when content stops authoring one, or the ground would stay levelled
        // under a station nobody says levels it.
        station.PadFlatRadiusKm = content.Pad?.FlatRadiusKm;
        station.PadBlendKm = content.Pad?.BlendKm;
        station.PadElevationKm = content.Pad?.ElevationKm;
    }

    /// <summary>
    /// Creature kinds and zones (task 216), and the removal of any content no longer authors.
    /// </summary>
    /// <remarks>
    /// Removed outright, as a retired deposit is, because nothing refers to either but each other: a creature's life
    /// is the game server's and never stored. Zones go before kinds, which they point at. Only when the pack authors
    /// creatures at all: a pack that says nothing about them is not a pack that says there are none.
    /// </remarks>
    private async Task UpsertCreaturesAsync(
        ContentPack pack, Dictionary<string, int> bodyIds, CancellationToken cancellationToken)
    {
        if (pack.Creatures.Count == 0)
        {
            return;
        }

        Dictionary<string, CreatureKind> kinds = await _database.CreatureKinds
            .ToDictionaryAsync(k => k.Key, StringComparer.Ordinal, cancellationToken);

        foreach (CreatureContent content in pack.Creatures)
        {
            if (!kinds.TryGetValue(content.Key, out CreatureKind? kind))
            {
                kind = new CreatureKind { Key = content.Key, Name = content.Name, Asset = content.Asset };
                _database.CreatureKinds.Add(kind);
                kinds[content.Key] = kind;
            }

            kind.Name = content.Name;
            kind.Asset = content.Asset;
            kind.Temper = content.Temper;
            kind.Health = content.Health;
            kind.WalkMetresPerSecond = content.WalkMetresPerSecond;
            kind.RunMetresPerSecond = content.RunMetresPerSecond;
            kind.NoticeMetres = content.NoticeMetres;
            kind.ChaseMetres = content.ChaseMetres;
            kind.RespawnSeconds = content.RespawnSeconds;
            kind.KillXp = content.KillXp;
            kind.AttackClip = content.Attack?.Clip ?? "";
            kind.AttackDamage = content.Attack?.Damage ?? 0;
            kind.AttackEverySeconds = content.Attack?.EverySeconds ?? 0.0;
        }

        await _database.SaveChangesAsync(cancellationToken);

        Dictionary<string, CreatureZone> zones = await _database.CreatureZones
            .ToDictionaryAsync(z => z.Key, StringComparer.Ordinal, cancellationToken);

        foreach (CreatureZoneContent content in pack.CreatureZones)
        {
            double x = content.Direction[0];
            double y = content.Direction[1];
            double z = content.Direction[2];
            double length = Math.Sqrt((x * x) + (y * y) + (z * z));

            if (!zones.TryGetValue(content.Key, out CreatureZone? zone))
            {
                zone = new CreatureZone { Key = content.Key };
                _database.CreatureZones.Add(zone);
                zones[content.Key] = zone;
            }

            zone.BodyId = bodyIds[content.Body];
            zone.CreatureKindId = kinds[content.Creature].Id;
            zone.Count = content.Count;
            zone.RadiusMetres = content.RadiusMetres;
            zone.DirectionX = x / length;
            zone.DirectionY = y / length;
            zone.DirectionZ = z / length;
        }

        await _database.SaveChangesAsync(cancellationToken);

        HashSet<string> authoredZones = pack.CreatureZones.Select(z => z.Key).ToHashSet(StringComparer.Ordinal);
        _database.CreatureZones.RemoveRange(zones.Values.Where(z => !authoredZones.Contains(z.Key)));
        await _database.SaveChangesAsync(cancellationToken);

        HashSet<string> authoredKinds = pack.Creatures.Select(c => c.Key).ToHashSet(StringComparer.Ordinal);
        _database.CreatureKinds.RemoveRange(kinds.Values.Where(k => !authoredKinds.Contains(k.Key)));
        await _database.SaveChangesAsync(cancellationToken);
    }

    private async Task UpsertResourceNodesAsync(
        ContentPack pack,
        Dictionary<string, int> systemIds,
        Dictionary<string, int> bodyIds,
        Dictionary<string, int> itemIds,
        Dictionary<string, int> skillIds,
        CancellationToken cancellationToken)
    {
        if (pack.ResourceNodes.Count == 0)
        {
            return;
        }

        Dictionary<string, ResourceNode> existing = await _database.ResourceNodes
            .ToDictionaryAsync(n => n.Key, StringComparer.Ordinal, cancellationToken);

        foreach (ResourceNodeContent content in pack.ResourceNodes)
        {
            int bodyId = bodyIds[content.Body];

            // Normalised on load, so content can be authored as whole numbers rather than as unit
            // vectors, and every consumer gets a direction it can use without checking.
            double x = content.Direction[0];
            double y = content.Direction[1];
            double z = content.Direction[2];

            double length = Math.Sqrt((x * x) + (y * y) + (z * z));

            x /= length;
            y /= length;
            z /= length;

            ResourceNode node = existing.TryGetValue(content.Key, out ResourceNode? found)
                ? found
                : new ResourceNode { Key = content.Key };

            node.StarSystemId = systemIds[
                pack.Bodies.Single(b => b.Key == content.Body).System];
            node.BodyId = bodyId;
            node.ItemDefId = itemIds[content.Item];
            node.SkillId = skillIds[content.Skill];
            node.RequiredLevel = content.RequiredLevel;
            node.QuantityMax = content.QuantityMax;
            node.RespawnSeconds = content.RespawnSeconds;
            node.DirectionX = x;
            node.DirectionY = y;
            node.DirectionZ = z;

            // Resolved the same way a recipe's tool is, and by key rather than by id, so authors
            // never write a database identifier. An unknown key throws here rather than seeding a
            // node nobody can ever gather from.
            node.RequiredToolItemDefId =
                content.RequiredTool is string tool ? itemIds[tool] : null;

            if (!existing.ContainsKey(content.Key))
            {
                _database.ResourceNodes.Add(node);
            }
        }

        await _database.SaveChangesAsync(cancellationToken);

        // <strong>And a deposit content no longer authors is removed (task 184).</strong> Nothing
        // ever did this, so a deposit deleted from the file, or renamed in it, went on being served
        // from the database for as long as the database lived: still on its old body, still
        // gatherable, and invisible to the validator, which reads the file. When ferrite became
        // Terra's alone, the Capital would have kept three ferrite deposits that content said were
        // gone, breaking the planet-lock with nothing anywhere looking wrong.
        //
        // Safe for deposits in a way it is not for the rest of the pack: nothing refers to one but
        // its own pools, which are respawn bookkeeping and go with it. A recipe, a quest or a station
        // has jobs, journals and hangars hanging off it, and removing those is a different question.
        //
        // Only when the pack authors deposits at all, which the early return above already decides:
        // a pack that says nothing about deposits is not a pack that says there are none.
        HashSet<string> authored = pack.ResourceNodes
            .Select(n => n.Key)
            .ToHashSet(StringComparer.Ordinal);

        List<ResourceNode> retired = [.. existing.Values.Where(n => !authored.Contains(n.Key))];

        if (retired.Count == 0)
        {
            return;
        }

        long[] retiredIds = [.. retired.Select(n => n.Id)];

        // The pools first, and saved first. The foreign key restricts deletes, so removing a node
        // somebody has gathered from fails while its pool still points at it.
        List<ResourceNodeState> pools = await _database.ResourceNodeStates
            .Where(s => retiredIds.Contains(s.ResourceNodeId))
            .ToListAsync(cancellationToken);

        _database.ResourceNodeStates.RemoveRange(pools);
        await _database.SaveChangesAsync(cancellationToken);

        _database.ResourceNodes.RemoveRange(retired);
        await _database.SaveChangesAsync(cancellationToken);
    }

    /// <summary>
    /// The shape of one content file. Every section is optional, so a file can define just one
    /// kind of thing.
    /// </summary>
    private sealed record ContentFile(
        IReadOnlyList<SkillContent>? Skills,
        IReadOnlyList<ItemContent>? Items,
        IReadOnlyList<RecipeContent>? Recipes,
        IReadOnlyList<QuestContent>? Quests,
        IReadOnlyList<StarSystemContent>? Systems,
        IReadOnlyList<BodyContent>? Bodies,
        IReadOnlyList<StationContent>? Stations,
        IReadOnlyList<ResourceNodeContent>? ResourceNodes,
        FactionSpaceContent? FactionSpace = null,
        IReadOnlyList<CreatureContent>? Creatures = null,
        IReadOnlyList<CreatureZoneContent>? CreatureZones = null,
        IReadOnlyList<WeaponTreesContent>? WeaponTrees = null);
}
