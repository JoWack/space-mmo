using Microsoft.EntityFrameworkCore;
using SpaceMMO.Data.Entities;
using SpaceMMO.Data.Market;
using SpaceMMO.Domain.Combat;
using SpaceMMO.Domain.Economy;
using SpaceMMO.Domain.Progression;

namespace SpaceMMO.Data.Combat;

/// <summary>A weapon's trees and what one character has done with them.</summary>
/// <param name="Points">Points its level has given, spent or not.</param>
/// <param name="Taken">The keys of the nodes taken, in the trees' order.</param>
/// <param name="Equipped">The actives on Q, R and F by key, null for an empty one. Always three.</param>
/// <param name="ResetPrice">What taking every point back costs now.</param>
public sealed record WeaponBuild(
    string SkillKey,
    string Name,
    int Level,
    int Points,
    IReadOnlyList<WeaponTreeNode> Nodes,
    IReadOnlyList<string> Taken,
    IReadOnlyList<string?> Equipped,
    Credits ResetPrice);

/// <summary>A spend, a change of key or a reset that may not happen, with a reason a client can act on.</summary>
public sealed class WeaponTreeRefusedException(string reason, string message) : Exception(message)
{
    public string Reason { get; } = reason;
}

/// <summary>
/// A character's weapon points and the three actives on their keys (ADR-0019 point 5, task 231 step 3).
/// </summary>
/// <remarks>
/// <para>
/// <strong>The rules are <see cref="WeaponBuilds"/>'s</strong>; this reads what they need under the character's lock and
/// writes what they allow. The game server never decides a spend: it reads the three on the keys with the weapon
/// (<see cref="CombatService.StatusAsync"/>) and grants them.
/// </para>
/// <para>
/// <strong>Not in a fight</strong>, as Joe decided for equipment on 16 October: within ten seconds of dealing or taking
/// damage nothing changes. Three actives at a time means nothing if a fight can be spent swapping them.
/// </para>
/// </remarks>
public sealed class WeaponTreeService(SpaceMmoDbContext database, TimeProvider? clock = null)
{
    private readonly SpaceMmoDbContext _database =
        database ?? throw new ArgumentNullException(nameof(database));

    private readonly TimeProvider _clock = clock ?? TimeProvider.System;

    /// <summary>One weapon's trees and this character's place in them.</summary>
    /// <exception cref="WeaponTreeRefusedException"><c>no_tree</c>, if the skill is no weapon's or has no trees.</exception>
    public async Task<WeaponBuild> ReadAsync(
        int characterId, string skillKey, CancellationToken cancellationToken = default)
    {
        Skill? skill = await _database.Skills
            .AsNoTracking()
            .SingleOrDefaultAsync(s => s.Key == skillKey, cancellationToken);

        List<WeaponTreeNode> nodes = skill is null
            ? []
            : await _database.WeaponTreeNodes
                .AsNoTracking()
                .Where(n => n.SkillId == skill.Id)
                .OrderBy(n => n.Ordinal)
                .ToListAsync(cancellationToken);

        if (skill is null || nodes.Count == 0)
        {
            throw new WeaponTreeRefusedException("no_tree", $"'{skillKey}' is not a weapon with trees.");
        }

        long xp = await _database.CharacterSkills
            .Where(s => s.CharacterId == characterId && s.SkillId == skill.Id)
            .Select(s => s.Xp)
            .SingleOrDefaultAsync(cancellationToken);

        // Untracked: ApplyAsync reads before and after changing the keys in the database itself, and a row it had already
        // read would come back as it was.
        Dictionary<int, int?> taken = await _database.CharacterWeaponNodes
            .AsNoTracking()
            .Where(t => t.CharacterId == characterId && t.SkillId == skill.Id)
            .ToDictionaryAsync(t => t.WeaponTreeNodeId, t => t.EquippedSlot, cancellationToken);

        var equipped = new string?[WeaponBuilds.EquippedCount];

        foreach (WeaponTreeNode node in nodes)
        {
            if (taken.GetValueOrDefault(node.Id) is int slot)
            {
                equipped[slot] = node.Key;
            }
        }

        int level = SkillCurve.LevelForXp(xp);

        return new WeaponBuild(
            skill.Key,
            skill.Name,
            level,
            WeaponTree.PointsUnlockedAt(level),
            nodes,
            [.. nodes.Where(n => taken.ContainsKey(n.Id)).Select(n => n.Key)],
            equipped,
            WeaponBuilds.ResetPrice(level));
    }

    /// <summary>
    /// Spends points on nodes and puts actives on the keys, all of it or none: an active may be taken and put on a key
    /// in one go.
    /// </summary>
    /// <param name="take">Nodes to spend a point on each; one already taken is left as it is. May be empty.</param>
    /// <param name="equipped">The three on the keys from now on, or null to leave them.</param>
    /// <exception cref="WeaponTreeRefusedException">With the rule's reason, <c>in_combat</c> or <c>no_tree</c>.</exception>
    public async Task<WeaponBuild> ApplyAsync(
        int characterId,
        string skillKey,
        IReadOnlyCollection<string> take,
        IReadOnlyList<string?>? equipped,
        CancellationToken cancellationToken = default)
    {
        ArgumentNullException.ThrowIfNull(take);

        await using var transaction = await _database.Database.BeginTransactionAsync(cancellationToken);

        await LockOutOfCombatAsync(characterId, cancellationToken);

        WeaponBuild before = await ReadAsync(characterId, skillKey, cancellationToken);
        WeaponNode[] rules = [.. before.Nodes.Select(n => n.AsRule())];

        HashSet<string> had = [.. before.Taken];
        HashSet<string> taken = [.. had, .. take];

        // Nothing new to take is nothing to judge: a build a change of content left short can still change its keys.
        if (taken.Count > had.Count && WeaponBuilds.WhyNotTaken(rules, taken, before.Level) is { } notTaken)
        {
            throw new WeaponTreeRefusedException(notTaken, $"Those points cannot be spent so: {notTaken}.");
        }

        if (equipped is not null && WeaponBuilds.WhyNotEquipped(rules, taken, equipped) is { } notEquipped)
        {
            throw new WeaponTreeRefusedException(notEquipped, $"Those abilities cannot be equipped so: {notEquipped}.");
        }

        int skillId = before.Nodes[0].SkillId;

        _database.CharacterWeaponNodes.AddRange(before.Nodes
            .Where(n => taken.Contains(n.Key) && !had.Contains(n.Key))
            .Select(n => new CharacterWeaponNode { CharacterId = characterId, SkillId = skillId, WeaponTreeNodeId = n.Id }));

        await _database.SaveChangesAsync(cancellationToken);

        if (equipped is not null)
        {
            // Off first, then on: two abilities trading keys would otherwise both be on one for a moment.
            IQueryable<CharacterWeaponNode> mine = _database.CharacterWeaponNodes
                .Where(t => t.CharacterId == characterId && t.SkillId == skillId);

            await mine.ExecuteUpdateAsync(s => s.SetProperty(t => t.EquippedSlot, (int?)null), cancellationToken);

            for (int slot = 0; slot < equipped.Count; slot++)
            {
                if (equipped[slot] is { } key)
                {
                    int? on = slot;

                    await mine
                        .Where(t => t.WeaponTreeNode!.Key == key)
                        .ExecuteUpdateAsync(s => s.SetProperty(t => t.EquippedSlot, on), cancellationToken);
                }
            }
        }

        WeaponBuild after = await ReadAsync(characterId, skillKey, cancellationToken);

        await transaction.CommitAsync(cancellationToken);

        return after;
    }

    /// <summary>Takes every point of one weapon back, and everything off its keys, for the price at its level.</summary>
    /// <param name="priceSeen">
    /// What the player was told it costs. A level gained since can have raised it, from free above all, and nobody is
    /// charged a price they did not see.
    /// </param>
    /// <exception cref="WeaponTreeRefusedException">
    /// <c>nothing_spent</c>, <c>price_changed</c>, <c>in_combat</c> or <c>no_tree</c>.
    /// </exception>
    /// <exception cref="InsufficientFundsException">If the credits cannot be paid.</exception>
    public async Task<WeaponBuild> ResetAsync(
        int characterId, string skillKey, Credits priceSeen, CancellationToken cancellationToken = default)
    {
        await using var transaction = await _database.Database.BeginTransactionAsync(cancellationToken);

        Character character = await LockOutOfCombatAsync(characterId, cancellationToken);
        WeaponBuild before = await ReadAsync(characterId, skillKey, cancellationToken);

        if (before.Taken.Count == 0)
        {
            throw new WeaponTreeRefusedException("nothing_spent", "There are no points to take back.");
        }

        Credits price = before.ResetPrice;

        if (price != priceSeen)
        {
            throw new WeaponTreeRefusedException("price_changed", $"A reset costs {price} now, not {priceSeen}.");
        }

        if (character.Balance < price)
        {
            throw new InsufficientFundsException(characterId, price, character.Balance);
        }

        int skillId = before.Nodes[0].SkillId;

        await _database.CharacterWeaponNodes
            .Where(t => t.CharacterId == characterId && t.SkillId == skillId)
            .ExecuteDeleteAsync(cancellationToken);

        if (!price.IsZero)
        {
            await _database.Database.ExecuteSqlInterpolatedAsync(
                $"UPDATE characters SET balance = balance - {price.MinorUnits} WHERE id = {characterId}",
                cancellationToken);

            _database.LedgerEntries.Add(new LedgerEntry
            {
                CharacterId = characterId,
                DeltaCredits = -price,
                Reason = LedgerReason.WeaponReset,
                ReferenceId = skillId,
                CreatedAt = _clock.GetUtcNow(),
            });

            await _database.SaveChangesAsync(cancellationToken);
        }

        WeaponBuild after = await ReadAsync(characterId, skillKey, cancellationToken);

        await transaction.CommitAsync(cancellationToken);

        return after;
    }

    /// <summary>The character, locked first as everywhere, and refused within ten seconds of a fight.</summary>
    private async Task<Character> LockOutOfCombatAsync(int characterId, CancellationToken cancellationToken)
    {
        List<Character> locked = await _database.Characters
            .FromSqlInterpolated($"SELECT * FROM characters WHERE id = {characterId} FOR UPDATE")
            .AsNoTracking()
            .ToListAsync(cancellationToken);

        Character character = locked.Count == 1
            ? locked[0]
            : throw new InvalidOperationException($"Character {characterId} does not exist.");

        return character.LastCombatAt is { } at && _clock.GetUtcNow() - at < CombatHealth.RegenDelay
            ? throw new WeaponTreeRefusedException(
                "in_combat", $"Abilities cannot be changed within {CombatHealth.RegenDelay.TotalSeconds:0} s of a fight.")
            : character;
    }
}
