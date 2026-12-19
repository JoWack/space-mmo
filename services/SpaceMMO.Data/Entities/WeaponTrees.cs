using SpaceMMO.Domain.Combat;

namespace SpaceMMO.Data.Entities;

/// <summary>One place in a weapon's tree, from <c>data/weapons/</c> (task 231). Content: rewritten by every seed.</summary>
/// <remarks>
/// A node the pack stops naming is deleted, and the point everyone spent on it comes back: what is spent is counted from
/// the nodes taken, never stored beside them.
/// </remarks>
public class WeaponTreeNode
{
    public int Id { get; set; }

    /// <summary>The weapon's skill, whose level gives the points.</summary>
    public int SkillId { get; set; }

    public Skill? Skill { get; set; }

    /// <summary>Unique among the weapon's nodes; the game server grants an active by it.</summary>
    public required string Key { get; set; }

    public required string Name { get; set; }

    public required string TreeKey { get; set; }

    public required string TreeName { get; set; }

    /// <summary>What the tree is about, beside its name on the screen.</summary>
    public required string TreeTheme { get; set; }

    public WeaponNodeKind Kind { get; set; }

    /// <summary>The key of the active an upgrade belongs to; null for every other kind.</summary>
    public string? Upgrades { get; set; }

    /// <summary>What it does, for the player to read.</summary>
    public required string Effect { get; set; }

    /// <summary>How long an active waits between uses, as the player is told; null for every other kind.</summary>
    public int? CooldownSeconds { get; set; }

    /// <summary>Its place in the authored order, across both trees.</summary>
    public int Ordinal { get; set; }

    public WeaponNode AsRule() => new(Key, TreeKey, Kind, Upgrades);
}

/// <summary>A point a character has spent: one node of one weapon, and which key it is on, if any.</summary>
public class CharacterWeaponNode
{
    public int CharacterId { get; set; }

    public Character? Character { get; set; }

    public int WeaponTreeNodeId { get; set; }

    public WeaponTreeNode? WeaponTreeNode { get; set; }

    /// <summary>The node's skill, kept here so the table itself can refuse two abilities on one key of one weapon.</summary>
    public int SkillId { get; set; }

    public Skill? Skill { get; set; }

    /// <summary>0, 1 or 2 for Q, R or F; null for a node on no key.</summary>
    public int? EquippedSlot { get; set; }
}
