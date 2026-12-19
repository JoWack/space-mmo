#include "SpaceMMOWeaponTreePlan.h"

#include "SpaceMMOAbilitySystem.h"
#include "SpaceMMOStationWork.h"

namespace
{
	// The approved mock's rows and sizes.
	constexpr double ActiveRow = 130.0;
	constexpr double UpgradeRow = 215.0;
	constexpr double UpgradeAside = 42.0;
	constexpr double PassiveRow = 320.0;
	constexpr double CapstoneRow = 450.0;
	constexpr double ActiveSize = 82.0;
	constexpr double UpgradeSize = 46.0;
	constexpr double PassiveSize = 64.0;
	constexpr double CapstoneSize = 78.0;

	/** Between the parts of a line. */
	const TCHAR* const PartsDot = TEXT(" \u00B7 ");
}

void FSpaceMMOWeaponTreePlan::SetBuild(const FBackendWeaponBuild& InBuild)
{
	Build = InBuild;
	Prune();
}

const FBackendWeaponNode* FSpaceMMOWeaponTreePlan::Find(const FString& Key) const
{
	return Build.Nodes.FindByPredicate([&Key](const FBackendWeaponNode& Node) { return Node.Key == Key; });
}

bool FSpaceMMOWeaponTreePlan::MayLearn(const FBackendWeaponNode& Node) const
{
	if (!Node.Upgrades.IsEmpty() && !Has(Node.Upgrades))
	{
		return false;
	}

	return Node.Kind != EBackendWeaponNodeKind::Capstone || PointsIn(Node.TreeKey, false) >= Build.PointsBeforeCapstone;
}

ESpaceMMOTreeNodeState FSpaceMMOWeaponTreePlan::StateOf(const FString& Key) const
{
	if (Build.Taken.Contains(Key))
	{
		return ESpaceMMOTreeNodeState::Learned;
	}

	if (Pending.Contains(Key))
	{
		return ESpaceMMOTreeNodeState::Pending;
	}

	const FBackendWeaponNode* const Node = Find(Key);

	return Node != nullptr && MayLearn(*Node) ? ESpaceMMOTreeNodeState::Open : ESpaceMMOTreeNodeState::Locked;
}

int32 FSpaceMMOWeaponTreePlan::PointsLeft() const
{
	return Build.Points - Build.Taken.Num() - Pending.Num();
}

int32 FSpaceMMOWeaponTreePlan::PointsIn(const FString& TreeKey, const bool bWithCapstone) const
{
	int32 Points = 0;

	for (const FBackendWeaponNode& Node : Build.Nodes)
	{
		if (Node.TreeKey == TreeKey && Has(Node.Key) && (bWithCapstone || Node.Kind != EBackendWeaponNodeKind::Capstone))
		{
			++Points;
		}
	}

	return Points;
}

void FSpaceMMOWeaponTreePlan::Prune()
{
	int32 Dropped = 0;

	do
	{
		Dropped = Pending.RemoveAll([this](const FString& Key)
		{
			const FBackendWeaponNode* const Node = Find(Key);

			return Node == nullptr || Build.Taken.Contains(Key) || !MayLearn(*Node);
		});
	}
	while (Dropped > 0);

	// Fewer points than planned for, after somebody else's hand in it: the last chosen go first.
	while (PointsLeft() < 0 && !Pending.IsEmpty())
	{
		Pending.Pop();
		Prune();
	}
}

bool FSpaceMMOWeaponTreePlan::Toggle(const FString& Key)
{
	switch (StateOf(Key))
	{
	case ESpaceMMOTreeNodeState::Pending:
		Pending.Remove(Key);
		Prune();

		return true;

	case ESpaceMMOTreeNodeState::Open:
		if (PointsLeft() <= 0)
		{
			return false;
		}

		Pending.Add(Key);

		return true;

	default:
		return false;
	}
}

FString FSpaceMMOWeaponTreePlan::KeyOf(const FString& NodeKey) const
{
	const int32 Slot = NodeKey.IsEmpty() ? INDEX_NONE : Build.Equipped.Find(NodeKey);

	return Slot == INDEX_NONE ? FString() : FString(USpaceMMOAbilitySystemComponent::SlotKey(Slot));
}

bool FSpaceMMOWeaponTreePlan::CanEquip(const FString& NodeKey) const
{
	const FBackendWeaponNode* const Node = Find(NodeKey);

	return Node != nullptr && Node->Kind == EBackendWeaponNodeKind::Active && Build.Taken.Contains(NodeKey);
}

TOptional<TArray<FString>> FSpaceMMOWeaponTreePlan::EquippedWith(const FString& NodeKey, const int32 Slot) const
{
	if (!CanEquip(NodeKey) || Slot < 0 || Slot >= FBackendWeaponBuild::SlotCount)
	{
		return {};
	}

	TArray<FString> Equipped = Build.Equipped;
	Equipped.SetNum(FBackendWeaponBuild::SlotCount);

	if (Equipped[Slot] == NodeKey)
	{
		return {};
	}

	if (const int32 From = Equipped.Find(NodeKey); From != INDEX_NONE)
	{
		Equipped[From] = Equipped[Slot];
	}

	Equipped[Slot] = NodeKey;

	return Equipped;
}

TArray<FString> FSpaceMMOWeaponTreePlan::Trees() const
{
	TArray<FString> Keys;

	for (const FBackendWeaponNode& Node : Build.Nodes)
	{
		Keys.AddUnique(Node.TreeKey);
	}

	return Keys;
}

TArray<FSpaceMMOWeaponTreePlan::FPlace> FSpaceMMOWeaponTreePlan::PlacesIn(const FString& TreeKey) const
{
	TArray<const FBackendWeaponNode*> Actives;
	TArray<const FBackendWeaponNode*> Passives;
	TArray<FPlace> Places;

	for (const FBackendWeaponNode& Node : Build.Nodes)
	{
		if (Node.TreeKey != TreeKey)
		{
			continue;
		}

		if (Node.Kind == EBackendWeaponNodeKind::Active)
		{
			Actives.Add(&Node);
		}
		else if (Node.Kind == EBackendWeaponNodeKind::Passive)
		{
			Passives.Add(&Node);
		}
		else if (Node.Kind == EBackendWeaponNodeKind::Capstone)
		{
			Places.Add({&Node, FVector2D(TreeWidth * 0.5, CapstoneRow), CapstoneSize});
		}
	}

	// Each in the middle of its share of the row.
	const auto Across = [](const int32 Index, const int32 Count) { return TreeWidth * (Index + 0.5) / Count; };

	for (int32 Index = 0; Index < Actives.Num(); ++Index)
	{
		const double X = Across(Index, Actives.Num());
		Places.Add({Actives[Index], FVector2D(X, ActiveRow), ActiveSize});

		TArray<const FBackendWeaponNode*> Upgrades;

		for (const FBackendWeaponNode& Node : Build.Nodes)
		{
			if (Node.TreeKey == TreeKey && Node.Upgrades == Actives[Index]->Key)
			{
				Upgrades.Add(&Node);
			}
		}

		for (int32 Upgrade = 0; Upgrade < Upgrades.Num(); ++Upgrade)
		{
			const double Aside = (2 * Upgrade - (Upgrades.Num() - 1)) * UpgradeAside;
			Places.Add({Upgrades[Upgrade], FVector2D(X + Aside, UpgradeRow), UpgradeSize});
		}
	}

	for (int32 Index = 0; Index < Passives.Num(); ++Index)
	{
		Places.Add({Passives[Index], FVector2D(Across(Index, Passives.Num()), PassiveRow), PassiveSize});
	}

	return Places;
}

FString FSpaceMMOWeaponTreePlan::KindLine(const FBackendWeaponNode& Node) const
{
	switch (Node.Kind)
	{
	case EBackendWeaponNodeKind::Active:
		return FString::Printf(TEXT("Active%s%d s cooldown"), PartsDot, Node.CooldownSeconds);

	case EBackendWeaponNodeKind::Upgrade:
	{
		const FBackendWeaponNode* const Of = Find(Node.Upgrades);

		return Of != nullptr ? FString::Printf(TEXT("Upgrade to %s"), *Of->Name) : FString(TEXT("Upgrade"));
	}

	case EBackendWeaponNodeKind::Capstone:
		return TEXT("Capstone");

	default:
		return TEXT("Passive");
	}
}

FString FSpaceMMOWeaponTreePlan::StateLine(const FBackendWeaponNode& Node) const
{
	switch (StateOf(Node.Key))
	{
	case ESpaceMMOTreeNodeState::Learned:
	{
		const FString On = KeyOf(Node.Key);

		if (!On.IsEmpty())
		{
			return FString::Printf(TEXT("Learned%sequipped on %s"), PartsDot, *On);
		}

		return Node.Kind == EBackendWeaponNodeKind::Active ? FString::Printf(TEXT("Learned%sdrag it onto a key"), PartsDot)
			: FString(TEXT("Learned"));
	}

	case ESpaceMMOTreeNodeState::Pending:
		return TEXT("Pending: Apply to learn, or click again to take it back");

	case ESpaceMMOTreeNodeState::Open:
		return PointsLeft() > 0 ? TEXT("Click to learn: 1 point") : TEXT("No points to spend");

	default:
	{
		const FBackendWeaponNode* const Of = Find(Node.Upgrades);

		return Of != nullptr ? FString::Printf(TEXT("Learn %s first"), *Of->Name)
			: FString::Printf(TEXT("Needs %d points in this tree"), Build.PointsBeforeCapstone);
	}
	}
}

FString FSpaceMMOWeaponTreePlan::PointsLine(const FString& TreeKey) const
{
	const int32 Points = PointsIn(TreeKey, true);

	return FString::Printf(TEXT("%d %s in this tree"), Points, Points == 1 ? TEXT("point") : TEXT("points"));
}

FString FSpaceMMOWeaponTreePlan::CapstoneLine(const FString& TreeKey) const
{
	const int32 Points = PointsIn(TreeKey, false);
	const FBackendWeaponNode* const Any =
		Build.Nodes.FindByPredicate([&TreeKey](const FBackendWeaponNode& Node) { return Node.TreeKey == TreeKey; });

	return Points >= Build.PointsBeforeCapstone || Any == nullptr
		? FString(TEXT("Open"))
		: FString::Printf(TEXT("Needs %d points in %s%s%d / %d"), Build.PointsBeforeCapstone, *Any->TreeName, PartsDot, Points,
			Build.PointsBeforeCapstone);
}

FString FSpaceMMOWeaponTreePlan::LevelLine(const float Progress) const
{
	FString Line = FString::Printf(TEXT("Level %d"), Build.Level);

	if (Progress >= 0.0f && Progress < 1.0f)
	{
		Line += FString::Printf(TEXT("%s%d%% to %d"), PartsDot, FMath::FloorToInt32(Progress * 100.0f), Build.Level + 1);
	}

	return Line + PartsDot
		+ (Build.NextPointLevel > 0 ? FString::Printf(TEXT("next point at level %d"), Build.NextPointLevel)
			: FString(TEXT("every point earned")));
}

FString FSpaceMMOWeaponTreePlan::SpentLine() const
{
	return FString::Printf(
		TEXT("%d spent%s%d of %d earned"), Build.Taken.Num() + Pending.Num(), PartsDot, Build.Points, Build.PointCount);
}

FString FSpaceMMOWeaponTreePlan::ApplyLine() const
{
	return Pending.IsEmpty() ? FString(TEXT("Apply"))
		: FString::Printf(TEXT("Apply %d %s"), Pending.Num(), Pending.Num() == 1 ? TEXT("point") : TEXT("points"));
}

FString FSpaceMMOWeaponTreePlan::ResetLine(const bool bConfirming) const
{
	return bConfirming ? FString::Printf(TEXT("Press again to reset%s%s"), PartsDot, *FSpaceMMOStationWork::RepairCredits(Build.ResetMinorUnits))
		: FString(TEXT("Reset all points"));
}

FString FSpaceMMOWeaponTreePlan::OnKeyLine(const FBackendWeaponNode& Node) const
{
	return FString::Printf(TEXT("%s%s%d s"), *Node.TreeName, PartsDot, Node.CooldownSeconds);
}
