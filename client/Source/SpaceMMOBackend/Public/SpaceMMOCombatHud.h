#pragma once

#include "Blueprint/UserWidget.h"
#include "CoreMinimal.h"

#include "SpaceMMOCombatHud.generated.h"

struct FBackendDeathCosts;

/** One line of the death panel's table of what a death cost (task 103). */
struct SPACEMMOBACKEND_API FSpaceMMODeathLine
{
	enum class EKind : uint8
	{
		/** Column names, or the worn gear's heading: spaced capitals. */
		Heading,

		/** A material, how many dropped and how many were destroyed; or a worn item and its condition. */
		Row,

		/** A sentence: where the dropped half is, or why nothing was lost. */
		Note,
	};

	EKind Kind = EKind::Note;

	FString Name;

	/** The middle column: dropped. */
	FString Middle;

	/** The right column: destroyed, or a worn item's condition before and after. */
	FString Right;

	bool operator==(const FSpaceMMODeathLine& Other) const
	{
		return Kind == Other.Kind && Name == Other.Name && Middle == Other.Middle && Right == Other.Right;
	}
};

/** What the rule for a health bar over somebody, or some creature, needs to know of them (task 218). */
struct SPACEMMOBACKEND_API FSpaceMMOBarFacts
{
	bool bDead = false;

	/** You hit them within TargetBarSeconds. */
	bool bHitLately = false;

	/** A creature chasing or clawing you. */
	bool bHuntsYou = false;

	/** A creature, or a player of the other faction. */
	bool bEnemy = false;

	/** How far from you, in metres. */
	double Metres = 0.0;
};

/**
 * What fighting puts on screen (task 194), as Joe approved the mock on 16 October: your health at bottom centre,
 * the name and a thin bar over whoever you are hitting, each hit's damage where it landed (gold for the head), and
 * when you die, a panel saying who killed you with one button to come back.
 *
 * <strong>Health bars are red, always, and glow harder as health runs low</strong> (Joe, 16 October, changing the
 * mock's ice blue). A faint glow sits behind every bar; under half health it brightens and starts to pulse, faster
 * the lower it goes.
 *
 * Reads everything from the possessed pawn's combat component, which the server keeps current; it decides nothing.
 * Built by SpaceMMOBuildMenus. Does not set its own visibility: see <c>ASpaceMMOPlayerController::UpdateHudContext</c>.
 */
UCLASS()
class SPACEMMOBACKEND_API USpaceMMOCombatHud : public UUserWidget
{
	GENERATED_BODY()

public:
	/**
	 * How hard a health bar glows at a fraction of full health: a faint 0.15 above half, rising to 1 at nothing.
	 * Pure and static, so the rule is tested without a widget.
	 */
	static float GlowStrength(float HealthFraction);

	/** How fast the glow pulses, in beats a second: none above half, faster as health falls. */
	static float PulseRate(float HealthFraction);

	/** "1,640 / 2,000". */
	static FString HealthLine(int32 Health, int32 MaxHealth);

	/** "KILLED BY ORENTHAL", or "KILLED" when nobody is named. */
	static FString DeathTitle(const FString& Killer);

	/**
	 * The death panel's table of what the death cost (task 103), as Joe chose it on 19 October: each material lost,
	 * how many dropped and how many were destroyed; then each worn item's condition before and after. Pure, for the
	 * tests.
	 *
	 * <code>
	 * LOST                       DROPPED  DESTROYED
	 * Ferrite Ore                   5         5
	 * Dropped where you fell for 10 minutes. Anyone can take it.
	 * WORN GEAR                          -10 condition
	 * Laser Rifle                       100 -> 90
	 * </code>
	 */
	static TArray<FSpaceMMODeathLine> DeathLines(const FBackendDeathCosts& Report);

	/** "72 / 100": what is left of the stamina pool, rounded down, so a dodge's 25 never shows as there when it is not. */
	static FString StaminaLine(double Stamina, double MaxStamina);

	/**
	 * The stamina bar's colour, Seconds after a dodge was refused for want of stamina: a flash, back to amber over a
	 * third of a second (Joe, 19 October: the bar flashes once, nothing else). Negative for never.
	 */
	static FLinearColor StaminaColour(double SecondsSinceRefused);

	/** How long a damage number floats before it is gone, and how long a target's bar stays after the last hit. */
	static constexpr double NumberSeconds = 0.9;

	/**
	 * INTERRUPTED under a hit's number, so long after it (task 231): how far it has risen from where it began, in this
	 * HUD's units, and how solid it is, nothing once gone. Pure, for the tests.
	 */
	static void InterruptedAt(double SecondsSince, double& OutRisen, float& OutOpacity);
	static constexpr double TargetBarSeconds = 5.0;

	/**
	 * Whether a bar is over them, as Joe approved on 13 December (task 218): never over the dead; over whoever you
	 * hit lately and a creature hunting you; and with "Always show enemy health bars" set, over every creature and
	 * every player of the other faction within EnemyBarMetres. Pure, for the tests.
	 */
	static bool ShowsBar(const FSpaceMMOBarFacts& Facts, bool bAlwaysShowEnemies);

	/** How near an enemy must be for the setting to bar them: a Predator's chase range. WoW's default is about 40 m. */
	static constexpr double EnemyBarMetres = 60.0;

	/** How far over the top of a creature's body its bar's name sits, in metres. */
	static constexpr double CreatureBarClearanceMetres = 0.45;

	/**
	 * Where a bar over somebody stands, its bottom centre, in widget space: a person's from what is drawn of them; a
	 * creature's from its feet, over the top of its body, since a long body lying across a curved world has a far taller
	 * box than it is. False when that is not on screen.
	 */
	static bool BarAnchor(const APlayerController* Controller, const AActor* Target, FVector2D& OutPosition);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& Geometry, float DeltaSeconds) override;

	UFUNCTION()
	void HandleRespawnClicked();

	/** Bottom centre: your health. Shown on foot once health is known. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<class UWidget> HealthPanel;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<class UTextBlock> HealthLabelText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<class UTextBlock> HealthValueText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<class UProgressBar> HealthBar;

	/** The glow behind the bar. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<class UImage> HealthGlow;

	/** Under health: your stamina (task 195), thin and amber, always shown with it. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<class UTextBlock> StaminaLabelText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<class UTextBlock> StaminaValueText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<class UProgressBar> StaminaBar;

	/** Centre: shown while dead. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<class UWidget> DeathPanel;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<class UTextBlock> DeathTitleText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<class UTextBlock> DeathNoteText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<class UButton> RespawnButton;

	/** A full-screen canvas the bars over heads and the damage numbers are placed on. */
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<class UCanvasPanel> MarksCanvas;

private:
	/** One bar over one head, made the first time it is needed and reused. */
	struct FTargetMark
	{
		TWeakObjectPtr<AActor> Target;
		TObjectPtr<class UVerticalBox> Box = nullptr;
		TObjectPtr<class UTextBlock> Name = nullptr;
		TObjectPtr<class UProgressBar> Bar = nullptr;
		TObjectPtr<class UImage> Glow = nullptr;
	};

	FTargetMark& MarkFor(AActor* Target);

	class UTextBlock* TextAt(TArray<TObjectPtr<class UTextBlock>>& Pool, int32 Index);

	/** Pinpoint's marks, over the bars (task 233). Made at run time for the reason the death panel's table is. */
	UPROPERTY()
	TObjectPtr<class USpaceMMOMarkLayer> MarkLayer;

	/** The weapons and the abilities on Q, R and F, under health (task 231), made at run time likewise. */
	UPROPERTY()
	TObjectPtr<class USpaceMMOAbilityBar> AbilityBar;

	void StyleBar(class UProgressBar* Bar, class UImage* Glow, float Fraction, double Now) const;

	TArray<FTargetMark> Marks;

	/**
	 * Lays the table out again when what it shows has changed. Its box is made at run time, under the death panel's
	 * title, rather than in the Blueprint: the HUD's asset is shared with work on its other parts, and a binary asset
	 * changed in two places cannot be merged.
	 */
	void ShowDeathLines(const TArray<FSpaceMMODeathLine>& Lines);

	UPROPERTY()
	TObjectPtr<class UVerticalBox> DeathLossTable;

	TArray<FSpaceMMODeathLine> ShownDeathLines;

	/** The pawn's count of refused dodges as last seen, and when the last one came, for the flash. */
	uint8 SeenRefusals = 0;
	bool bSeenRefusals = false;
	double RefusedAt = -1.0;

	UPROPERTY()
	TArray<TObjectPtr<class UTextBlock>> Numbers;

	/** INTERRUPTED, for each hit that did: kept apart from the numbers, as its font is its own. */
	UPROPERTY()
	TArray<TObjectPtr<class UTextBlock>> Words;
};
