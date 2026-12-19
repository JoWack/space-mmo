#pragma once

#include "CoreMinimal.h"
#include "SpaceMMOBackendTypes.h"

/** How a place in a weapon's tree stands. */
enum class ESpaceMMOTreeNodeState : uint8
{
	/** Not yet: its active is not learned, or its tree has too few points for the capstone. */
	Locked,

	/** May be learned, points allowing. */
	Open,

	/** Chosen here and not sent: Apply spends the point. */
	Pending,

	Learned,
};

/**
 * What a player is planning on the weapon tree screen: what the API says they have, and what they have clicked since
 * (task 231 step 4). No widget in it, so every rule and every word of the screen is tested without one.
 *
 * <strong>The API decides.</strong> These are its rules again (WeaponBuilds in C#), so a click answers at once and the
 * screen never offers what would be refused.
 */
class SPACEMMOBACKEND_API FSpaceMMOWeaponTreePlan
{
public:
	/** Where a node is drawn within its tree, and how big across. */
	struct FPlace
	{
		const FBackendWeaponNode* Node = nullptr;
		FVector2D Centre = FVector2D::ZeroVector;
		double Size = 0.0;
	};

	/** A tree's own space, in the design's pixels. */
	static constexpr double TreeWidth = 700.0;

	/** What the API just said. Anything planned that still stands against it is kept. */
	void SetBuild(const FBackendWeaponBuild& InBuild);

	const FBackendWeaponBuild& GetBuild() const { return Build; }

	/** Planned and not sent, in the order chosen. */
	const TArray<FString>& GetPending() const { return Pending; }

	void ClearPending() { Pending.Reset(); }

	const FBackendWeaponNode* Find(const FString& Key) const;

	ESpaceMMOTreeNodeState StateOf(const FString& Key) const;

	/** Points not spent and not planned. */
	int32 PointsLeft() const;

	/** Points in a tree, planned ones too; with or without its capstone's, which does not count towards itself. */
	int32 PointsIn(const FString& TreeKey, bool bWithCapstone) const;

	/**
	 * A click on a node: plans a point on an open one, and takes a planned one back with whatever stood on it. False when
	 * it changes nothing.
	 */
	bool Toggle(const FString& Key);

	/** The key an ability is on, "Q", "R" or "F"; empty for none. */
	FString KeyOf(const FString& NodeKey) const;

	/** Whether an ability may be put on a key: a learned active. */
	bool CanEquip(const FString& NodeKey) const;

	/**
	 * The three keys with this ability on that one. What was there goes to the key this one left, if it was on one. Unset
	 * when it may not, or when it is there already.
	 */
	TOptional<TArray<FString>> EquippedWith(const FString& NodeKey, int32 Slot) const;

	/** The keys of its trees, in order. */
	TArray<FString> Trees() const;

	/** A tree's nodes and where they are: actives along the top with their upgrades under them, passives, the capstone. */
	TArray<FPlace> PlacesIn(const FString& TreeKey) const;

	// The screen's words.

	/** "Active - 12 s cooldown", "Upgrade to Pinpoint", "Passive", "Capstone". */
	FString KindLine(const FBackendWeaponNode& Node) const;

	/** Under a node's description: what it is now, and what a click would do. */
	FString StateLine(const FBackendWeaponNode& Node) const;

	/** "6 points in this tree", its capstone's too. */
	FString PointsLine(const FString& TreeKey) const;

	/** Under a capstone: how far it is from open. */
	FString CapstoneLine(const FString& TreeKey) const;

	/** "Level 31 - 64% to 32 - next point at level 32". Progress is 0 to 1, negative for not known. */
	FString LevelLine(float Progress) const;

	/** "6 spent - 8 of 20 earned". */
	FString SpentLine() const;

	/** "Apply 2 points". */
	FString ApplyLine() const;

	/** What the reset button says: its price, once it has been pressed and is to be pressed again. */
	FString ResetLine(bool bConfirming) const;

	/** Under an ability's name on its key: "Marksman - 12 s". */
	FString OnKeyLine(const FBackendWeaponNode& Node) const;

private:
	bool Has(const FString& Key) const { return Build.Taken.Contains(Key) || Pending.Contains(Key); }

	/** Whether what stands under it lets it be learned. */
	bool MayLearn(const FBackendWeaponNode& Node) const;

	/** Drops whatever is planned and no longer stands, until all of it does. */
	void Prune();

	FBackendWeaponBuild Build;
	TArray<FString> Pending;
};
