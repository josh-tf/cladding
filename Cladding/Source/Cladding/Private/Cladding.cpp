// The finishes as skins: what they change on which buildings, and their place in the Customizer.
#include "Cladding.h"
#include "Buildables/FGBuildable.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "FGRecipeManager.h"
#include "FGSchematicManager.h"
#include "Materials/MaterialInterface.h"
#include "Modules/ModuleManager.h"
#include "TimerManager.h"
#include "UObject/UObjectHash.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY(LogCladding);
IMPLEMENT_MODULE(FDefaultGameModuleImpl, Cladding)

namespace Cladding
{
/** Every building that can wear the skins, with the skins for its painted slot. Their model is a component called Body. */
TMap<const UClass *, UClass *> Wearers;

/** The slot with the game's factory paint. The other slots are decals and panels, in any order (the Splitter Vault's panel is first). */
int32 PaintedSlot(AActor *Building)
{
    const auto *Body = Building ? Cast<UStaticMeshComponent>(Building->GetDefaultSubobjectByName(TEXT("Body"))) : nullptr;
    const UStaticMesh *Model = Body ? Body->GetStaticMesh() : nullptr;
    return Model ? Model->GetStaticMaterials().IndexOfByPredicate([](const FStaticMaterial &Each) { return Each.MaterialSlotName == TEXT("factory"); }) : INDEX_NONE;
}

/** The names in assets/finishes.json: for each, scripts/make-assets.py makes a skin, a recipe and a material. In saves: never rename one. */
const TCHAR *const Finishes[] = {TEXT("Oak"), TEXT("Walnut"), TEXT("Carbon"), TEXT("Concrete"), TEXT("Brick"), TEXT("WhiteMarble"),
                                 TEXT("BlackMarble"), TEXT("Weathered"), TEXT("WornOrange"), TEXT("Riveted"), TEXT("Corrugated")};

UClass *Class(const TCHAR *Kind, const FString &Finish) { return LoadClass<UObject>(nullptr, *FString::Printf(TEXT("/Cladding/%s_%s.%s_%s_C"), Kind, *Finish, Kind, *Finish)); }
UClass *Skin(const FString &Finish) { return Class(TEXT("SkinDesc"), Finish); }

void Dress(AActor *Actor)
{
    static const auto *Skins = FindFProperty<FClassProperty>(AFGBuildable::StaticClass(), TEXT("mFactorySkinClass"));
    UClass *const *Worn = Wearers.Find(Actor->GetClass());
    if (Skins && Worn)
        Skins->SetObjectPropertyValue_InContainer(Actor, *Worn);
}

/** What the Customizer shows. Set here rather than in the generated assets, so that scripts/localize.py finds the text. */
void Label(const FString &Finish, UClass *Worn, UClass *Recipe)
{
    const struct
    {
        const TCHAR *Finish;
        FText Name, About;
    } Texts[] = {
        {TEXT("Oak"), NSLOCTEXT("Cladding", "Oak", "Oak"), NSLOCTEXT("Cladding", "OakInfo", "Pale oak boards, with smoked oak on the second colour's parts.")},
        {TEXT("Walnut"), NSLOCTEXT("Cladding", "Walnut", "Walnut"), NSLOCTEXT("Cladding", "WalnutInfo", "Dark walnut boards, with pale maple on the second colour's parts.")},
        {TEXT("Carbon"), NSLOCTEXT("Cladding", "Carbon", "Carbon"), NSLOCTEXT("Cladding", "CarbonInfo", "Glossy carbon weave, with flat black on the second colour's parts.")},
        {TEXT("Concrete"), NSLOCTEXT("Cladding", "Concrete", "Concrete"), NSLOCTEXT("Cladding", "ConcreteInfo", "Grey cast concrete, with darker concrete on the second colour's parts.")},
        {TEXT("Brick"), NSLOCTEXT("Cladding", "Brick", "Brick"), NSLOCTEXT("Cladding", "BrickInfo", "Red brick, with grey concrete on the second colour's parts.")},
        {TEXT("WhiteMarble"), NSLOCTEXT("Cladding", "WhiteMarble", "White Marble"), NSLOCTEXT("Cladding", "WhiteMarbleInfo", "Polished white marble, with brushed gold on the second colour's parts.")},
        {TEXT("BlackMarble"), NSLOCTEXT("Cladding", "BlackMarble", "Black Marble"), NSLOCTEXT("Cladding", "BlackMarbleInfo", "Polished black marble, with brushed gold on the second colour's parts.")},
        {TEXT("Weathered"), NSLOCTEXT("Cladding", "Weathered", "Weathered"), NSLOCTEXT("Cladding", "WeatheredInfo", "Chipped pale paint, with bare rust on the second colour's parts.")},
        {TEXT("WornOrange"), NSLOCTEXT("Cladding", "WornOrange", "Worn Orange"), NSLOCTEXT("Cladding", "WornOrangeInfo", "Chipped orange paint, with dark steel on the second colour's parts.")},
        {TEXT("Riveted"), NSLOCTEXT("Cladding", "Riveted", "Riveted"), NSLOCTEXT("Cladding", "RivetedInfo", "Riveted metal plates, with dark steel on the second colour's parts.")},
        {TEXT("Corrugated"), NSLOCTEXT("Cladding", "Corrugated", "Corrugated"), NSLOCTEXT("Cladding", "CorrugatedInfo", "Weathered corrugated steel, with bare rust on the second colour's parts.")},
    };
    for (const auto &Each : Texts)
    {
        if (Finish != Each.Finish)
            continue;
        auto *Shown = Worn->GetDefaultObject<UFGItemDescriptor>();
        Shown->mDisplayName = Each.Name;
        Shown->mDescription = Each.About;
        if (const auto *Name = FindFProperty<FTextProperty>(Recipe, TEXT("mDisplayName")))
            Name->SetPropertyValue_InContainer(Recipe->GetDefaultObject(), Each.Name);
    }
}

void SetUp()
{
    UClass *const BySlot[] = {UCladdingSkins::StaticClass(), UCladdingSkinsSlot1::StaticClass(), UCladdingSkinsSlot2::StaticClass()};
    TArray<TSubclassOf<UFGRecipe>> Recipes;
    for (const TCHAR *Finish : Finishes)
    {
        UClass *Worn = Skin(Finish), *Recipe = Class(TEXT("Recipe"), Finish);
        auto *Material = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Cladding/MI_%s.MI_%s"), Finish, Finish));
        if (!Worn || !Recipe || !Material)
        {
            UE_LOG(LogCladding, Error, TEXT("%s did not load: nothing can be painted with it"), Finish);
            continue;
        }
        // Only class defaults point at these, and the garbage collector does not follow those once they are in its permanent pool.
        Worn->AddToRoot();
        Recipe->AddToRoot();
        Material->AddToRoot();
        Recipes.Add(Recipe);
        Label(Finish, Worn, Recipe);
        for (int32 Slot = 0; Slot < UE_ARRAY_COUNT(BySlot); ++Slot)
        {
            FFactorySkinComponentData Body;
            Body.ComponentName = TEXT("Body");
            Body.IndexToMaterialData.Add(FIndexToMaterialData(Slot, Material));
            BySlot[Slot]->GetDefaultObject<UCladdingSkins>()->mSkinToComponentGroupData.FindOrAdd(Worn).mComponentData = {Body};
        }
    }
    if (UClass *Remover = LoadClass<UFGRecipe>(nullptr, TEXT("/Game/FactoryGame/Buildable/-Shared/Customization/Skins/Recipe_SkinRemover.Recipe_SkinRemover_C")))
    {
        Remover->AddToRoot();
        Recipes.Add(Remover);
    }
    GetMutableDefault<UCladdingSchematic>()->Fill(Recipes);
    // By name, so that this runs without Hyperstorage too.
    for (const TCHAR *Name : {TEXT("/Script/Hyperstorage.HyperstorageContainer"), TEXT("/Script/Hyperstorage.HyperstorageTank")})
        if (const UClass *Parent = FindObject<UClass>(nullptr, Name))
        {
            TArray<UClass *> Kinds;
            GetDerivedClasses(Parent, Kinds);
            for (UClass *Kind : Kinds)
            {
                auto *Default = Cast<AActor>(Kind->GetDefaultObject());
                const int32 Slot = PaintedSlot(Default);
                if (Slot < 0 || Slot >= UE_ARRAY_COUNT(BySlot))
                {
                    UE_LOG(LogCladding, Warning, TEXT("%s has no painted part that a skin can cover (slot %d)"), *Kind->GetName(), Slot);
                    continue;
                }
                Wearers.Add(Kind, BySlot[Slot]);
                Dress(Default);
            }
        }
    // A building of a C++ class does not copy what was changed in its class defaults, so each one is told as it is made: before
    // it begins play, when the game puts a saved skin back on.
    FWorldDelegates::OnPreWorldInitialization.AddLambda([](UWorld *World, const UWorld::InitializationValues) {
        if (World->IsGameWorld())
            World->AddOnActorPreSpawnInitialization(FOnActorSpawned::FDelegate::CreateStatic(&Dress));
    });
    UE_LOG(LogCladding, Display, TEXT("%d finishes for %d kinds of building"), Recipes.Num() - 1, Wearers.Num());
}
} // namespace Cladding

#if CLADDING_SELFTEST
#include "SelfTest.inl"
#endif

UCladdingSchematic::UCladdingSchematic()
{
    mType = ESchematicType::EST_Custom;
    mDisplayName = NSLOCTEXT("Cladding", "Schematic", "Cladding");
    mTechTier = 0;
    mUnlocks.Add(CreateDefaultSubobject<UCladdingUnlock>(TEXT("Recipes")));
}

void UCladdingSchematic::Fill(const TArray<TSubclassOf<UFGRecipe>> &Recipes) { CastChecked<UCladdingUnlock>(mUnlocks[0])->Fill(Recipes); }

ACladdingSubsystem::ACladdingSubsystem() { ReplicationPolicy = ESubsystemReplicationPolicy::SpawnOnServer; }

void ACladdingSubsystem::BeginPlay()
{
    Super::BeginPlay();
    Unlock();
#if CLADDING_SELFTEST
    FTimerHandle Timer;
    GetWorldTimerManager().SetTimer(Timer, FTimerDelegate::CreateWeakLambda(this, [this] { FCladdingSelfTest{GetWorld()}.Run(); }), 10.f, false);
#endif
}

void ACladdingSubsystem::Unlock()
{
    AFGSchematicManager *Manager = AFGSchematicManager::Get(GetWorld());
    if (!Manager) // it can come after the mods' subsystems
        GetWorldTimerManager().SetTimer(Retry, this, &ACladdingSubsystem::Unlock, 1.f, false);
    else if (!Manager->IsSchematicPurchased(UCladdingSchematic::StaticClass()))
        Manager->GiveAccessToSchematic(UCladdingSchematic::StaticClass(), nullptr,
                                       ESchematicUnlockFlags::Force | ESchematicUnlockFlags::SuppressNarrativeMessages | ESchematicUnlockFlags::BlockTelemetry);
    else // a save from before a finish was added has the schematic but not that recipe
        for (const TCHAR *Finish : Cladding::Finishes)
            if (UClass *Recipe = Cladding::Class(TEXT("Recipe"), Finish); Recipe && !AFGRecipeManager::Get(GetWorld())->IsRecipeAvailable(Recipe))
                AFGRecipeManager::Get(GetWorld())->AddAvailableRecipe(Recipe);
}

void UCladdingGameInstanceModule::DispatchLifecycleEvent(ELifecyclePhase Phase)
{
    if (Phase == ELifecyclePhase::CONSTRUCTION)
        Cladding::SetUp();
    Super::DispatchLifecycleEvent(Phase);
}

UCladdingWorldModule::UCladdingWorldModule()
{
    bRootModule = true;
    ModSubsystems.Add(ACladdingSubsystem::StaticClass());
    mSchematics.Add(UCladdingSchematic::StaticClass());
}
