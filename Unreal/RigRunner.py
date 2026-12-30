"""Request MetaHuman facial DNA for the local Creator asset using Epic's service."""
import unreal as u
c=u.load_asset('/Game/RunnerCreator/MH_Rin.MH_Rin')
assert c
sub=u.get_editor_subsystem(u.MetaHumanCharacterEditorSubsystem)
u.log('RIN registering editor asset')
assert sub.try_add_object_to_edit(c)
try:
    request=u.MetaHumanCharacterAutoRiggingRequestParams()
    request.blocking=True
    request.report_progress=False
    request.rig_type=u.MetaHumanRigType.JOINTS_AND_BLEND_SHAPES
    u.log('RIN requesting joints and blendshapes')
    sub.request_auto_rigging(c,request)
    u.log('RIN auto-rig call returned; verify DNA in the editor log')
    u.EditorAssetLibrary.save_loaded_asset(c)
finally:
    sub.remove_object_to_edit(c)
