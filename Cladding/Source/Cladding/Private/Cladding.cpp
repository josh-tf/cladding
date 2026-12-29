// The finishes as skins: what they change on which buildings, and their place in the Customizer.
#include "Cladding.h"
#include "AbstractInstanceManager.h"
#include "Buildables/FGBuildable.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "FGBlueprintFunctionLibrary.h"
#include "FGBuildableSubsystem.h"
#include "FGColoredInstanceMeshProxy.h"
#include "FGLightweightBuildableSubsystem.h"
#include "FGRecipeManager.h"
#include "FGSchematicManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstance.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Modules/ModuleManager.h"
#include "Patching/NativeHookManager.h"
#include "Reflection/ClassGenerator.h"
#include "StaticParameterSet.h"
#include "TimerManager.h"
#include "UObject/UObjectHash.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY(LogCladding);
IMPLEMENT_MODULE(FDefaultGameModuleImpl, Cladding)

namespace Cladding
{
/** The names in assets/finishes.json: for each, scripts/make-assets.py makes a skin, a recipe and a material. In saves: never rename one. */
const TCHAR *const Finishes[] = {TEXT("Oak"), TEXT("Walnut"), TEXT("Carbon"), TEXT("Concrete"), TEXT("Brick"), TEXT("WhiteMarble"),
                                 TEXT("BlackMarble"), TEXT("Weathered"), TEXT("WornOrange"), TEXT("Riveted"), TEXT("Corrugated")};

UClass *Class(const TCHAR *Kind, const FString &Finish) { return LoadClass<UObject>(nullptr, *FString::Printf(TEXT("/Cladding/%s_%s.%s_%s_C"), Kind, *Finish, Kind, *Finish)); }
UClass *Skin(const FString &Finish) { return Class(TEXT("SkinDesc"), Finish); }

/** What a finish is made of, in the order of Finishes. A null Skin did not load. */
struct FFinish
{
    UClass *Skin = nullptr;
    UMaterialInterface *Atlas = nullptr, *Baked = nullptr;
};
TArray<FFinish> Loaded;
/** Every material of ours that a building can show, those made in Covered too. */
TSet<const UMaterialInterface *> Ours;

int32 FinishOf(const UClass *Skin) { return Skin ? Loaded.IndexOfByPredicate([Skin](const FFinish &Each) { return Each.Skin == Skin; }) : INDEX_NONE; }

/** A static switch of the game's material: the nearest instance that sets it decides. */
bool Switch(const UMaterialInterface *Stock, const FName Name)
{
    static const auto *Set = FindFProperty<FStructProperty>(UMaterialInstance::StaticClass(), TEXT("StaticParametersRuntime"));
    for (const auto *Each = Cast<UMaterialInstance>(Stock); Set && Each; Each = Cast<UMaterialInstance>(Each->Parent))
        for (const FStaticSwitchParameter &One : Set->ContainerPtrToValuePtr<FStaticParameterSetRuntimeData>(Each)->StaticSwitchParameters)
            if (One.ParameterInfo.Name == Name)
                return One.Value;
    return false;
}

/** A texture that an instance sets. The master's own default is a stand-in (a railing's), so it does not count. */
UTexture *Picture(const UMaterialInterface *Stock, const FName Name)
{
    for (const auto *Each = Cast<UMaterialInstance>(Stock); Each; Each = Cast<UMaterialInstance>(Each->Parent))
        for (const FTextureParameterValue &One : Each->TextureParameterValues)
            if (One.ParameterInfo.Name == Name)
                return One.ParameterValue;
    return nullptr;
}

/** What a part shows in this finish in place of the game's material, or null if it is not one that takes paint: decals, glass, screens, lights,
 *  the animated insides of a machine and the flat picture that stands in for one far away keep theirs. */
UMaterialInterface *Covered(const UMaterialInterface *Stock, int32 Finish)
{
    const UMaterial *Master = Stock ? Stock->GetMaterial() : nullptr;
    if (!Master || !Loaded.IsValidIndex(Finish) || !Loaded[Finish].Skin)
        return nullptr;
    static const FName Atlases[] = {TEXT("MM_Factory_Array"), TEXT("MM_Factory_LOD")};
    static const FName Stencil(TEXT("MM_BakedStencil_01"));
    static const FName Bakeds[] = {TEXT("MM_FactoryBaked"), TEXT("MM_FactoryBaked_Walls"), TEXT("MM_FactoryBaked_Beams"), TEXT("MM_FactoryBaked_Equipment"), Stencil};
    const FName Kind = Master->GetFName();
    if (MakeArrayView(Atlases).Contains(Kind))
        return Loaded[Finish].Atlas;
    const FString Path = Stock->GetPathName();
    if (!MakeArrayView(Bakeds).Contains(Kind) || Path.Contains(TEXT("/Props/"))) // the ornaments in the HUB
        return nullptr;
    if (!Path.StartsWith(TEXT("/Game/")) && Stock->GetName().Contains(TEXT("Light"))) // Hyperstorage's and others' lamps, whose colour says something
        return nullptr;
    // One for each material and finish, kept for good: buildings that share a material have to share ours to be drawn together.
    static TMap<TPair<FName, int32>, UMaterialInstanceDynamic *> Made;
    UMaterialInstanceDynamic *&Mine = Made.FindOrAdd({FName(*Path), Finish});
    if (Mine)
        return Mine;
    // The instance manager tells materials apart by name alone.
    Mine = UMaterialInstanceDynamic::Create(Loaded[Finish].Baked, GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UMaterialInstanceDynamic::StaticClass(), *FString::Printf(TEXT("%s_on_%s"), Finishes[Finish], *Stock->GetName())));
    Mine->AddToRoot();
    Ours.Add(Mine);
    const bool bStencil = Kind == Stencil;
    const TCHAR *const Pictures[][2] = {{TEXT("StockBC"), TEXT("Albedo")}, {TEXT("StockN"), TEXT("Normal")},
                                        {TEXT("StockM"), bStencil ? TEXT("Masks") : TEXT("ReflectionMap")}, {TEXT("StockA"), bStencil ? TEXT("MaskAO") : TEXT("AOMasks")}};
    for (const auto &[Name, Theirs] : Pictures)
        if (UTexture *Found = Picture(Stock, Theirs))
            Mine->SetTextureParameterValue(Name, Found);
    // Walls, foundations, roofs, beams and the like are covered whole: some have no paint of their own at all. Poles and other small machines get it on
    // their frames, as the big ones do. The HUB's furniture only where it is painted.
    Mine->SetScalarParameterValue(TEXT("Whole"), Path.Contains(TEXT("/Buildable/Building/")) ? 1 : Path.Contains(TEXT("/TradingPost/")) ? 0 : .5);
    Mine->SetScalarParameterValue(TEXT("Lit"), Switch(Stock, TEXT("UseEmissive")) ? 1 : 0);
    return Mine;
}

/** The parts of a building that its class keeps as data for the instance manager rather than as components. */
TArray<FInstanceData> Parts(const UClass *Kind)
{
    const UAbstractInstanceDataObject *Data = Kind->GetDefaultObject<AFGBuildable>()->GetLightweightInstanceData();
    return Data ? Data->GetInstanceData() : TArray<FInstanceData>();
}

/** The part's own materials with this finish over them, or as they are for INDEX_NONE. */
TArray<TObjectPtr<UMaterialInterface>> Materials(const FInstanceData &Part, int32 Finish)
{
    TArray<TObjectPtr<UMaterialInterface>> All = Part.OverridenMaterials;
    // With materials of its own, the instance manager files a mesh called SM_Name_2 under one key and looks for it under another, which is fatal.
    if (Part.StaticMesh && Part.StaticMesh->GetFName().GetNumber() != NAME_NO_NUMBER_INTERNAL)
        return All;
    for (int32 Slot = 0; Part.StaticMesh && Slot < Part.StaticMesh->GetStaticMaterials().Num(); ++Slot)
        if (UMaterialInterface *Cover = Covered(All.IsValidIndex(Slot) && All[Slot] ? All[Slot].Get() : Part.StaticMesh->GetMaterial(Slot), Finish))
        {
            All.SetNum(FMath::Max(All.Num(), Slot + 1));
            All[Slot] = Cover;
        }
    return All;
}

/** The kinds whose own components change. Their finish is tried out on the building itself, or its moving parts would stand still in the preview. */
TArray<TWeakObjectPtr<UClass>> Live;

/** The class that tells the game which parts of this kind of building change under which skin, or null if none can. The game wants a class for it,
 *  not an object, and the parts differ from building to building: one is made for each kind when the first of it is. */
UClass *SkinsFor(UClass *Kind)
{
    static TMap<TObjectKey<UClass>, UClass *> Known;
    static TMap<FString, UClass *> Made; // a building's class can be unloaded and come back, and a class can only be made once
    if (UClass *const *Found = Known.Find(Kind))
        return *Found;
    const FString Path = Kind->GetPathName();
    const auto Keep = [Kind](UClass *Skins) {
        const auto *Data = Skins ? Skins->GetDefaultObject<UCladdingSkins>() : nullptr;
        if (Data && Loaded.ContainsByPredicate([Data](const FFinish &Each) { const auto *Group = Data->mSkinToComponentGroupData.Find(Each.Skin); return Group && Group->mComponentData.Num(); }))
            Live.Add(Kind);
        return Known.Add(Kind, Skins);
    };
    if (UClass *const *Found = Made.Find(Path))
        return Keep(*Found);
    TMap<TSubclassOf<UFGFactoryCustomizationDescriptor_Skin>, FFactorySkinComponentGroup> Skins;
    if (UClass *Old = Kind->GetDefaultObject<AFGBuildable>()->GetFactorySkinClass_Native()) // the game's own, for FICSMAS
        UFGFactorySkinActorData::GetSkinComponentDataForSkinActorData(Old, Skins);
    TArray<UMeshComponent *> Meshes;
    UFGBlueprintFunctionLibrary::GetAllMeshComponentsInClass(Kind, Meshes);
    const TArray<FInstanceData> Instances = Parts(Kind);
    bool bAny = false;
    for (int32 Finish = 0; Finish < Loaded.Num(); ++Finish)
    {
        if (!Loaded[Finish].Skin)
            continue;
        FFactorySkinComponentGroup &Group = Skins.FindOrAdd(Loaded[Finish].Skin);
        Group.mComponentData.Reset();
        for (const UMeshComponent *Mesh : Meshes)
        {
            FFactorySkinComponentData Changes;
            for (int32 Slot = 0; Mesh && Slot < Mesh->GetNumMaterials(); ++Slot)
                if (UMaterialInterface *Cover = Covered(Mesh->GetMaterial(Slot), Finish))
                    Changes.IndexToMaterialData.Add(FIndexToMaterialData(Slot, Cover));
            if (Changes.IndexToMaterialData.IsEmpty())
                continue;
            Changes.ComponentName = *Mesh->GetName().Replace(TEXT("_GEN_VARIABLE"), TEXT("")); // as the game finds them on a building
            Group.mComponentData.Add(Changes);
        }
        bAny |= Group.mComponentData.Num() > 0 ||
                Instances.ContainsByPredicate([Finish](const FInstanceData &Part) { return Materials(Part, Finish) != Part.OverridenMaterials; });
    }
    UClass *Result = nullptr;
    if (bAny)
    {
        Result = FClassGenerator::GenerateSimpleClass(TEXT("/Script/Cladding"), *(TEXT("Skins") + Path.Replace(TEXT("/"), TEXT("_")).Replace(TEXT("."), TEXT("_"))), UCladdingSkins::StaticClass());
        Result->AddToRoot();
        Result->GetDefaultObject<UCladdingSkins>()->mSkinToComponentGroupData = MoveTemp(Skins);
    }
    return Keep(Made.Add(Path, Result));
}

#if !WITH_EDITOR
using FSkin = TSubclassOf<UFGFactoryCustomizationDescriptor_Skin>;
using FSkinScope = TCallScope<void (*)(AFGBuildable *, FSkin)>;
using FSkinHook = TFunction<void(FSkinScope &, AFGBuildable *, FSkin)>;
void HookSkins(FSkinHook Hook);
/** SUBSCRIBE_METHOD for a protected function: only naming it in an explicit instantiation is allowed, and the Windows compiler takes no other way. */
template <void (AFGBuildable::*Function)(FSkin)> struct TOpen
{
    friend void HookSkins(FSkinHook Hook)
    {
        using FInvoker = HookInvoker<void (AFGBuildable::*)(FSkin), Function>;
        FInvoker::InstallHook(TEXT("AFGBuildable::ApplySkinData"));
        FInvoker::AddHandlerBefore(MoveTemp(Hook));
    }
};
template struct TOpen<&AFGBuildable::ApplySkinData>;
#endif

/** Now that a look at a building is enough to try a finish on it, taking one off has to leave all else as it was. */
void Hook()
{
#if !WITH_EDITOR
    // Taking off a skin, the game gives every part the material of its class, so a lamp that had changed colour would lose it.
    HookSkins([](FSkinScope &Scope, AFGBuildable *Building, FSkin Skin) {
        const UClass *Worn = Building->GetFactorySkinClass_Native();
        if (!Worn || !Worn->IsChildOf<UCladdingSkins>())
            return;
        TSet<TPair<FName, int32>> Skinned;
        for (const auto &[Each, Group] : Worn->GetDefaultObject<UCladdingSkins>()->mSkinToComponentGroupData)
            for (const FFactorySkinComponentData &Part : Group.mComponentData)
                for (const FIndexToMaterialData &Slot : Part.IndexToMaterialData)
                    Skinned.Add({Part.ComponentName, Slot.Index});
        TArray<TTuple<UMeshComponent *, int32, UMaterialInterface *>> Others;
        for (UMeshComponent *Mesh : TInlineComponentArray<UMeshComponent *>(Building))
            for (int32 Slot = 0; !Mesh->IsA<UFGColoredInstanceMeshProxy>() && Slot < Mesh->GetNumMaterials(); ++Slot)
                if (!Skinned.Contains({Mesh->GetFName(), Slot}))
                    Others.Emplace(Mesh, Slot, Mesh->GetMaterial(Slot));
        Scope(Building, Skin);
        for (const auto &[Mesh, Slot, Material] : Others)
            if (Mesh->GetMaterial(Slot) != Material)
                Mesh->SetMaterial(Slot, Material);
    });
    // Putting the build gun away ends every preview, but only the colours: the skin stays on unless the building says it has to be looked at.
    const auto Clear = [](auto &, AFGBuildableSubsystem *Buildings) {
        static const auto *List = FindFProperty<FArrayProperty>(AFGBuildableSubsystem::StaticClass(), TEXT("mPreviewingCustomizationsList"));
        if (!List)
            return;
        for (const TObjectPtr<AActor> &Each : *List->ContainerPtrToValuePtr<TArray<TObjectPtr<AActor>>>(Buildings))
            if (auto *Building = Cast<AFGBuildable>(Each))
                Building->GetCustomizationData_Native().NeedsSkinUpdate = true;
    };
    SUBSCRIBE_METHOD(AFGBuildableSubsystem::ClearAllCustomizationPreviews, Clear);
#endif
}

void Dress(AActor *Actor)
{
    static const auto *Skins = FindFProperty<FClassProperty>(AFGBuildable::StaticClass(), TEXT("mFactorySkinClass"));
    if (!Skins || !Actor || !Actor->IsA<AFGBuildable>())
        return;
    if (UClass *Worn = SkinsFor(Actor->GetClass()))
        for (UObject *Each : {static_cast<UObject *>(Actor), Actor->GetClass()->GetDefaultObject()})
            Skins->SetObjectPropertyValue_InContainer(Each, Worn);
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
    TArray<TSubclassOf<UFGRecipe>> Recipes;
    for (const TCHAR *Finish : Finishes)
    {
        UClass *Worn = Skin(Finish), *Recipe = Class(TEXT("Recipe"), Finish);
        const auto Material = [Finish](const TCHAR *Prefix) { return LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Cladding/%s%s.%s%s"), Prefix, Finish, Prefix, Finish)); };
        FFinish &Made = Loaded.AddDefaulted_GetRef();
        Made.Atlas = Material(TEXT("MI_"));
        Made.Baked = Material(TEXT("MI_Baked_"));
        if (!Worn || !Recipe || !Made.Atlas || !Made.Baked)
        {
            UE_LOG(LogCladding, Error, TEXT("%s did not load: nothing can be painted with it"), Finish);
            continue;
        }
        Made.Skin = Worn;
        // Only class defaults and our own lists point at these, and the garbage collector does not follow those.
        for (UObject *Each : {static_cast<UObject *>(Worn), static_cast<UObject *>(Recipe), static_cast<UObject *>(Made.Atlas), static_cast<UObject *>(Made.Baked)})
            Each->AddToRoot();
        Ours.Add(Made.Atlas);
        Recipes.Add(Recipe);
        Label(Finish, Worn, Recipe);
    }
    if (UClass *Remover = LoadClass<UFGRecipe>(nullptr, TEXT("/Game/FactoryGame/Buildable/-Shared/Customization/Skins/Recipe_SkinRemover.Recipe_SkinRemover_C")))
    {
        Remover->AddToRoot();
        Recipes.Add(Remover);
    }
    GetMutableDefault<UCladdingSchematic>()->Fill(Recipes);
    // A building of a C++ class does not copy what was changed in its class defaults, so each one is told as it is made: before
    // it begins play, when the game puts a saved skin back on.
    FWorldDelegates::OnPreWorldInitialization.AddLambda([](UWorld *World, const UWorld::InitializationValues) {
        if (World->IsGameWorld())
            World->AddOnActorPreSpawnInitialization(FOnActorSpawned::FDelegate::CreateStatic(&Dress));
    });
    Hook();
    UE_LOG(LogCladding, Display, TEXT("%d finishes"), Recipes.Num() - 1);
}
} // namespace Cladding

bool UCladdingPainter::ShouldCreateSubsystem(UObject *Outer) const
{
    const auto *World = Cast<UWorld>(Outer);
    return World && World->IsGameWorld() && (CLADDING_SELFTEST || !IsRunningDedicatedServer()) && Super::ShouldCreateSubsystem(Outer);
}

void UCladdingPainter::Paint(const UClass *Kind, const TArray<FInstanceOwnerHandlePtr> &Handles, int32 Finish)
{
    TArray<FInstanceData> Parts;
    for (int32 Index = 0; Index < Handles.Num(); ++Index)
    {
        FInstanceOwnerHandlePtr Handle = Handles[Index];
        ULightweightHierarchicalInstancedStaticMeshComponent *Drawn = Handle && Handle->IsInstanced() ? Handle->GetInstanceComponent() : nullptr;
        if (!Drawn || Right.Contains({Drawn, Finish}))
            continue;
        if (Finish == INDEX_NONE && !Drawn->OverrideMaterials.ContainsByPredicate([](const UMaterialInterface *Each) { return Cladding::Ours.Contains(Each); }))
        {
            Right.Add({Drawn, Finish}); // as the game made it
            continue;
        }
        if (Parts.IsEmpty())
            Parts = Cladding::Parts(Kind);
        const auto Same = [Drawn](const FInstanceData &Part) { return Part.StaticMesh == Drawn->GetStaticMesh(); };
        const FInstanceData *Part = Parts.IsValidIndex(Index) && Same(Parts[Index]) ? &Parts[Index] : Parts.FindByPredicate(Same);
        TArray<TObjectPtr<UMaterialInterface>> Wanted = Part ? Cladding::Materials(*Part, Finish) : Drawn->OverrideMaterials;
        if (Wanted == Drawn->OverrideMaterials)
        {
            Right.Add({Drawn, Finish});
            continue;
        }
        FTransform Place;
        const FTransform At = Handle->GetWorldTransform();
        if (!Drawn->GetInstanceTransform(Handle->GetHandleID(), Place, true) || !Place.Equals(At, 1))
            continue; // moved out of sight while it is being built or worked on: next time round
        // An instance cannot change material: it is taken out and put back among those that have the new one. The handle stays the same
        // object, as the game holds on to it.
        FInstanceData New = *Part;
        New.OverridenMaterials = MoveTemp(Wanted);
        New.RelativeTransform = FTransform::Identity;
        New.bApplyRandomOffsetOnInstance = false; // it is in there already
        const int32 Floats = Drawn->NumCustomDataFloats, First = Handle->GetHandleID() * Floats;
        if (Floats > 0 && Drawn->PerInstanceSMCustomData.IsValidIndex(First + Floats - 1)) // its colours
            New.DefaultPerInstanceCustomData = TArray<float>(Drawn->PerInstanceSMCustomData.GetData() + First, Floats);
        AActor *Owner = Handle->GetOwner();
        AAbstractInstanceManager *Manager = AAbstractInstanceManager::GetInstanceManager(this);
        if (!Owner || !Manager)
            continue;
        FInstanceOwnerHandlePtr Gone = Handle;
        Manager->RemoveInstance(Gone);
        Manager->SetInstanced(Owner, At, New, Handle);
        ++Changed;
    }
}

void UCladdingPainter::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);
    // ponytail: goes round every piece, 2000 a frame, so paint can take a second to show in a huge factory. Hook the game's own paint call if that is too slow.
    int32 Looks = 2000;
    Changed = 0;
    const auto Busy = [&Looks, this] { return Looks-- > 0 && Changed < 200; };
    if (const auto *Pieces = AFGLightweightBuildableSubsystem::Get(GetWorld()))
    {
        const auto &All = Pieces->GetAllLightweightBuildableInstances();
        while (NextKind < Kinds.Num())
        {
            UClass *Kind = Kinds[NextKind].Get();
            const TArray<FRuntimeBuildableInstanceData> *Same = Kind ? All.Find(Kind) : nullptr;
            for (; Same && Next < Same->Num(); ++Next)
            {
                if (!Busy())
                    return;
                if (const FRuntimeBuildableInstanceData &Piece = (*Same)[Next]; Piece.IsValid())
                    Paint(Kind, Piece.Handles, Cladding::FinishOf(Piece.CustomizationData.SkinDesc));
            }
            ++NextKind;
            Next = 0;
        }
    }
    // Splitters, poles and others are buildings of their own and still drawn by the instance manager, which the game's skins do not reach.
    if (auto *Buildings = AFGBuildableSubsystem::Get(GetWorld()))
    {
        for (; Listed < Cladding::Live.Num(); ++Listed)
            if (UClass *Kind = Cladding::Live[Listed].Get())
                Buildings->mPreviewSkinsOnBuildablesList.AddUnique(Kind);
        for (const TArray<AFGBuildable *> &All = Buildings->GetAllBuildablesRef(); Next < All.Num(); ++Next)
        {
            if (!Busy())
                return;
            AFGBuildable *Building = All[Next];
            if (!IsValid(Building) || Building->GetIsLightweightTemporary() || !Building->GetLightweightInstanceData())
                continue;
            const int32 Finish = Cladding::FinishOf(Building->GetCustomizationData_Native().SkinDesc);
            if (Finish == INDEX_NONE && !Painted.Contains(Building))
                continue;
            TArray<FInstanceOwnerHandlePtr> Handles; // the game hands out a read-only view of its own
            for (const FInstanceHandlePtr &Each : Building->GetLightweightInstanceHandles().HandleArray)
                Handles.Add(StaticCastSharedPtr<FInstanceOwnershipHandle>(Each));
            Paint(Building->GetClass(), Handles, Finish);
            if (Finish != INDEX_NONE)
                Painted.Add(Building);
        }
    }
    Next = NextKind = 0;
    Kinds.Reset();
    if (const auto *Pieces = AFGLightweightBuildableSubsystem::Get(GetWorld()))
        for (const auto &[Kind, Same] : Pieces->GetAllLightweightBuildableInstances())
            Kinds.Add(Kind.Get());
}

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
    GetWorldTimerManager().SetTimer(Timer, FTimerDelegate::CreateWeakLambda(this, [this] { MakeShared<FCladdingSelfTest>(GetWorld())->Run(); }), 10.f, false);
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
