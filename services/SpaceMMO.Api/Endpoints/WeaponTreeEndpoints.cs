using SpaceMMO.Api.Auth;
using SpaceMMO.Data.Combat;
using SpaceMMO.Data.Market;
using SpaceMMO.Domain.Combat;
using SpaceMMO.Domain.Economy;

namespace SpaceMMO.Api.Endpoints;

/// <summary>A place in a weapon's tree, as the tree screen draws it. In the authored order, one tree after the other.</summary>
/// <param name="Upgrades">The key of the active an upgrade belongs to, or null.</param>
public sealed record WeaponNodeResponse(
    string Key,
    string Name,
    string TreeKey,
    string TreeName,
    string TreeTheme,
    WeaponNodeKind Kind,
    string? Upgrades,
    string Effect,
    int? CooldownSeconds);

/// <summary>A weapon's trees, and what this character has taken and equipped.</summary>
/// <param name="Points">Points its level has given, spent or not; one is spent per node taken.</param>
/// <param name="PointCount">Points a weapon gives in all.</param>
/// <param name="NextPointLevel">The level of the next point, or null once it has given them all.</param>
/// <param name="PointsBeforeCapstone">Points in a tree, other than the capstone's own, before its capstone opens.</param>
/// <param name="Equipped">The actives on Q, R and F by key, null for an empty one. Always three.</param>
/// <param name="ResetMinorUnits">What a reset costs now; send it back with the reset.</param>
public sealed record WeaponBuildResponse(
    string SkillKey,
    string Name,
    int Level,
    int Points,
    int PointCount,
    int? NextPointLevel,
    int PointsBeforeCapstone,
    IReadOnlyList<string> Taken,
    IReadOnlyList<string?> Equipped,
    long ResetMinorUnits,
    IReadOnlyList<WeaponNodeResponse> Nodes);

/// <param name="Take">Nodes to spend a point on each, or null for none.</param>
/// <param name="Equipped">The three on the keys from now on, null for an empty one; or null to leave them.</param>
public sealed record WeaponBuildApplyRequest(IReadOnlyList<string>? Take, IReadOnlyList<string?>? Equipped);

/// <param name="ResetMinorUnits">The price the player was shown.</param>
public sealed record WeaponBuildResetRequest(long ResetMinorUnits);

/// <summary>
/// A player's own weapon points and equipped abilities (task 231 step 3). Theirs to ask for, as equipment is: nothing
/// here asserts where they are or what they hit.
/// </summary>
public static class WeaponTreeEndpoints
{
    public static void MapWeaponTreeEndpoints(this IEndpointRouteBuilder routes)
    {
        RouteGroupBuilder group = routes.MapGroup("/characters/{characterId:int}/weapons/{skillKey}/tree").WithTags("Combat");

        group.MapGet("/", ReadAsync);
        group.MapPost("/apply", ApplyAsync);
        group.MapPost("/reset", ResetAsync);
    }

    private static Task<IResult> ReadAsync(
        int characterId, string skillKey, HttpContext context, Caller caller, WeaponTreeService trees,
        CancellationToken cancellation) =>
        ForOwnerAsync(characterId, context, caller, () => trees.ReadAsync(characterId, skillKey, cancellation), cancellation);

    /// <summary>Spends points and equips, all or nothing. 409 with the rule's reason when it may not.</summary>
    private static Task<IResult> ApplyAsync(
        int characterId, string skillKey, WeaponBuildApplyRequest request, HttpContext context, Caller caller,
        WeaponTreeService trees, CancellationToken cancellation) =>
        ForOwnerAsync(
            characterId,
            context,
            caller,
            () => trees.ApplyAsync(characterId, skillKey, request.Take ?? [], request.Equipped, cancellation),
            cancellation);

    /// <summary>Takes every point back, for the price shown.</summary>
    private static Task<IResult> ResetAsync(
        int characterId, string skillKey, WeaponBuildResetRequest request, HttpContext context, Caller caller,
        WeaponTreeService trees, CancellationToken cancellation) =>
        ForOwnerAsync(
            characterId,
            context,
            caller,
            () => trees.ResetAsync(characterId, skillKey, Credits.FromMinorUnits(request.ResetMinorUnits), cancellation),
            cancellation);

    private static async Task<IResult> ForOwnerAsync(
        int characterId, HttpContext context, Caller caller, Func<Task<WeaponBuild>> act, CancellationToken cancellation)
    {
        OwnershipResult owned = await caller.OwnedCharacterAsync(context, characterId, cancellation);

        if (owned.Status != OwnershipStatus.Owned)
        {
            return owned.ToProblem();
        }

        try
        {
            WeaponBuild build = await act();

            return Results.Ok(new WeaponBuildResponse(
                build.SkillKey,
                build.Name,
                build.Level,
                build.Points,
                WeaponTree.PointCount,
                build.Points < WeaponTree.PointCount ? WeaponTree.LevelOfPoint(build.Points + 1) : null,
                WeaponBuilds.PointsBeforeCapstone,
                build.Taken,
                build.Equipped,
                build.ResetPrice.MinorUnits,
                [.. build.Nodes.Select(n => new WeaponNodeResponse(
                    n.Key, n.Name, n.TreeKey, n.TreeName, n.TreeTheme, n.Kind, n.Upgrades, n.Effect, n.CooldownSeconds))]));
        }
        catch (WeaponTreeRefusedException refused) when (refused.Reason == "no_tree")
        {
            return Results.Problem(title: refused.Message, statusCode: StatusCodes.Status404NotFound);
        }
        catch (WeaponTreeRefusedException refused)
        {
            return Results.Conflict(new { error = refused.Message, reason = refused.Reason });
        }
        catch (InsufficientFundsException refused)
        {
            return Results.Conflict(new { error = refused.Message, reason = "insufficient_funds" });
        }
    }
}
