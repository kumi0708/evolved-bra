"""Create an editable local MetaHuman and assign the running hairstyle."""
import unreal as u
assets = u.EditorAssetLibrary
name = '/Game/RunnerCreator/MH_Rin'
u.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous(['/MetaHumanCharacter/Optional/Presets','/Game/RunnerCreator'],True)
source=u.load_asset('/MetaHumanCharacter/Optional/Presets/Aoi.Aoi')
u.log('RIN preset '+str(source))
if not assets.does_asset_exist(name):
    c = u.AssetToolsHelpers.get_asset_tools().duplicate_asset('MH_Rin','/Game/RunnerCreator',source)
else:
    c = assets.load_asset(name)
assert isinstance(c,u.MetaHumanCharacter), str(c)
u.log("RIN character "+str(c))
hair = u.load_asset('/MetaHumanCharacter/Optional/Grooms/Bindings/Hair/WI_Hair_S_LowPonytail')
assert hair
collection = c.internal_collection
key = collection.try_add_item_from_wardrobe_item('Hair',hair)
assert key
selection = u.MetaHumanPipelineSlotSelection(slot_name='Hair',selected_item=key)
ok=collection.default_instance.try_add_slot_selection(selection)
assert ok, "Hair slot selection failed"
assert assets.save_loaded_asset(c,False)
u.log('RIN saved')
