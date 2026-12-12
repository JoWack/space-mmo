namespace SpaceMMO.Domain.Creatures;

/// <summary>How a creature treats a player who comes near (docs/worlds/capital.md, agreed by Joe 12 December).</summary>
/// <remarks>Stored and served as a name: append, never reorder.</remarks>
public enum CreatureTemper
{
    /// <summary>Attacks anyone who comes near.</summary>
    Hostile = 0,

    /// <summary>Leaves people alone until hurt; then it, and its kind nearby, fight back (218).</summary>
    Neutral = 1,

    /// <summary>Runs from anyone who comes near.</summary>
    Skittish = 2,
}

/// <summary>Distances along a body's ground, as the game draws it.</summary>
public static class CreatureGround
{
    /// <summary>
    /// The radius every body is drawn at, in kilometres, whatever its <c>radiusKm</c> says: the client's compiled-in
    /// starting planet (<c>USpaceMMOWorldSubsystem::StartingPlanet()</c>). Distances on the ground, which zones and
    /// chases are measured in, are distances on a sphere this size. <c>TheShippedFactionSpaceFitsTheSystemTests</c>
    /// keeps its own copy for the same reason: the server cannot read the client's.
    /// </summary>
    public const double DrawnRadiusKm = 20.0;

    /// <summary>
    /// How far apart two points on a body are along its ground, in kilometres, from their directions from its centre.
    /// The directions need not be unit length; neither may be zero.
    /// </summary>
    public static double GroundKilometres(double[] a, double[] b)
    {
        ArgumentNullException.ThrowIfNull(a);
        ArgumentNullException.ThrowIfNull(b);

        double la = Math.Sqrt((a[0] * a[0]) + (a[1] * a[1]) + (a[2] * a[2]));
        double lb = Math.Sqrt((b[0] * b[0]) + (b[1] * b[1]) + (b[2] * b[2]));
        double cosine = ((a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2])) / (la * lb);

        return Math.Acos(Math.Clamp(cosine, -1.0, 1.0)) * DrawnRadiusKm;
    }
}
