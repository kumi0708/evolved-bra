"""Prepare a local render cache from the MetaHuman Creator editing session."""
import unreal as u
c=u.load_asset('/Game/RunnerCreator/MH_Rin.MH_Rin')
sub=u.get_editor_subsystem(u.MetaHumanCharacterEditorSubsystem)
assert c and sub.try_add_object_to_edit(c)
try:
    assert u.LabMode.bake_runner()
finally:
    sub.remove_object_to_edit(c)
