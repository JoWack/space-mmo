using SpaceMMO.Domain.Creatures;

namespace SpaceMMO.Data.Entities;

/// <summary>A kind of creature, from <c>data/creatures/</c> (task 216). Content: rewritten by every seed.</summary>
/// <remarks>
/// Only what the content says. A creature's place, health and temper while it lives are the game server's and never
/// stored (docs/worlds/capital.md, ADR-0018): only what a kill pays (task 218).
/// </remarks>
public class CreatureKind
{
    public int Id { get; set; }

    public required string Key { get; set; }

    public required string Name { get; set; }

    /// <summary>The folder its mesh and clips are in under <c>/Game/Creatures/</c>.</summary>
    public required string Asset { get; set; }

    public CreatureTemper Temper { get; set; }

    public int Health { get; set; }

    public double WalkMetresPerSecond { get; set; }

    public double RunMetresPerSecond { get; set; }

    public double NoticeMetres { get; set; }

    public double ChaseMetres { get; set; }

    public int RespawnSeconds { get; set; }

    /// <summary>Weapon XP paid on the kill to each who hurt it (task 218).</summary>
    public int KillXp { get; set; }

    /// <summary>Its plain attack's clip, by name (task 218).</summary>
    public string AttackClip { get; set; } = "";

    /// <summary>What each blow of its attack takes off.</summary>
    public int AttackDamage { get; set; }

    /// <summary>From the start of one attack to the start of the next.</summary>
    public double AttackEverySeconds { get; set; }
}

/// <summary>Where creatures of one kind live on a body, and how many (task 216).</summary>
public class CreatureZone
{
    public int Id { get; set; }

    public required string Key { get; set; }

    public int BodyId { get; set; }

    public Body? Body { get; set; }

    public int CreatureKindId { get; set; }

    public CreatureKind? CreatureKind { get; set; }

    public int Count { get; set; }

    public double RadiusMetres { get; set; }

    /// <summary>The zone's centre, a unit direction from the body's centre.</summary>
    public double DirectionX { get; set; }

    public double DirectionY { get; set; }

    public double DirectionZ { get; set; }
}
