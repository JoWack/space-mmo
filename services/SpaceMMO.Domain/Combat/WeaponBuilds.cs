using SpaceMMO.Domain.Economy;

namespace SpaceMMO.Domain.Combat;

/// <summary>What a place in a weapon's tree is (docs/weapons/laser-rifle.md).</summary>
/// <remarks>Persisted and sent as a number; append, never reorder.</remarks>
public enum WeaponNodeKind
{
    /// <summary>An ability, put on one of three keys to be used.</summary>
    Active = 0,

    /// <summary>Changes one active, and needs it taken.</summary>
    Upgrade = 1,

    /// <summary>Always on once taken.</summary>
    Passive = 2,

    /// <summary>The end of a tree: open after ten other points in it.</summary>
    Capstone = 3,
}

/// <summary>A place in a weapon's tree, as the rules see it.</summary>
/// <param name="Upgrades">The active an upgrade belongs to; null for every other kind.</param>
public readonly record struct WeaponNode(string Key, string Tree, WeaponNodeKind Kind, string? Upgrades);

/// <summary>
/// What a weapon's points may be spent on, which actives may be on the keys, and what a reset costs (ADR-0015 and
/// 0019 point 5, task 231 step 3).
/// </summary>
/// <remarks>
/// <para>
/// <strong>Judged as a whole, not point by point.</strong> Points are spent several at a time (the tree screen holds
/// them until Apply), so what is asked is whether everything taken together stands: an upgrade may arrive with its
/// active, and a capstone with the tenth point under it, in any order.
/// </para>
/// <para>A refusal is a reason for a client to act on, as everywhere; null is allowed.</para>
/// </remarks>
public static class WeaponBuilds
{
    /// <summary>Points in a tree, other than the capstone's own, before its capstone opens.</summary>
    public const int PointsBeforeCapstone = 10;

    /// <summary>Actives on the keys at a time, from either tree: Q, R and F.</summary>
    public const int EquippedCount = 3;

    /// <summary>The last weapon level at which a reset costs nothing: about the first five points.</summary>
    public const int LastFreeResetLevel = 20;

    /// <summary>What each level past <see cref="LastFreeResetLevel"/> adds to a reset, in whole credits.</summary>
    /// <remarks>
    /// Claude's pick, for Joe to tune ("free at low levels, then credits later", 17 December): 100 credits at 21 and
    /// 5,000 at 70, where the last point is, which is a day's capped quest income.
    /// </remarks>
    public const int ResetCreditsPerLevel = 100;

    /// <summary>Why a weapon at this level may not have these nodes taken, or null if it may.</summary>
    public static string? WhyNotTaken(
        IEnumerable<WeaponNode> nodes, IReadOnlySet<string> taken, int level)
    {
        ArgumentNullException.ThrowIfNull(nodes);
        ArgumentNullException.ThrowIfNull(taken);

        WeaponNode[] has = [.. nodes.Where(n => taken.Contains(n.Key))];

        if (has.Length != taken.Count)
        {
            return "unknown_node";
        }

        if (has.Length > WeaponTree.PointsUnlockedAt(level))
        {
            return "not_enough_points";
        }

        if (has.Any(n => n.Upgrades is { } active && !taken.Contains(active)))
        {
            return "needs_active";
        }

        bool capstoneShort = has.Any(c => c.Kind == WeaponNodeKind.Capstone
            && has.Count(n => n.Tree == c.Tree && n.Kind != WeaponNodeKind.Capstone) < PointsBeforeCapstone);

        return capstoneShort ? "needs_points_in_tree" : null;
    }

    /// <summary>Why these may not be the actives on the keys, or null if they may. A null entry is an empty key.</summary>
    public static string? WhyNotEquipped(
        IEnumerable<WeaponNode> nodes, IReadOnlySet<string> taken, IReadOnlyList<string?> equipped)
    {
        ArgumentNullException.ThrowIfNull(nodes);
        ArgumentNullException.ThrowIfNull(taken);
        ArgumentNullException.ThrowIfNull(equipped);

        if (equipped.Count != EquippedCount)
        {
            return "wrong_slots";
        }

        string[] keys = [.. equipped.OfType<string>()];

        if (keys.Distinct(StringComparer.Ordinal).Count() != keys.Length)
        {
            return "equipped_twice";
        }

        if (keys.Any(k => !taken.Contains(k)))
        {
            return "not_taken";
        }

        return keys.Any(k => !nodes.Any(n => n.Key == k && n.Kind == WeaponNodeKind.Active)) ? "not_an_ability" : null;
    }

    /// <summary>What taking every point of a weapon back costs at this level.</summary>
    public static Credits ResetPrice(int level) =>
        Credits.FromWholeCredits((long)Math.Max(0, level - LastFreeResetLevel) * ResetCreditsPerLevel);
}
