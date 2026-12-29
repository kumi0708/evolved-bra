"""Regenerate M_Studio with UnrealEditor-Cmd -run=pythonscript."""
from pathlib import Path
import unreal as u

lib = u.MaterialEditingLibrary
path = '/Game/M_Studio'
mat = u.EditorAssetLibrary.load_asset(path) if u.EditorAssetLibrary.does_asset_exist(path) else u.AssetToolsHelpers.get_asset_tools().create_asset('M_Studio','/Game',u.Material,u.MaterialFactoryNew())
lib.delete_all_material_expressions(mat)
mat.set_editor_property('two_sided', True)
mat.set_editor_property('shading_model', u.MaterialShadingModel.MSM_UNLIT)
node = lib.create_material_expression(mat,u.MaterialExpressionCustom,-400,0)
names = ['Tint','Coord','Detail','SurfaceN','EyeDir']
pins = []
for name in names:
    pin = u.CustomInput()
    pin.set_editor_property('input_name',name)
    pins.append(pin)
node.set_editor_property('inputs',pins)
node.set_editor_property('code',Path(__file__).with_name('Studio.hlsl').read_text())
for i,cls in enumerate([u.MaterialExpressionVertexColor,u.MaterialExpressionTextureCoordinate,u.MaterialExpressionTextureCoordinate,u.MaterialExpressionPixelNormalWS,u.MaterialExpressionCameraVectorWS]):
    src = lib.create_material_expression(mat,cls,-800,i*210)
    if i==2:
        src.set_editor_property('coordinate_index',1)
    assert lib.connect_material_expressions(src,'',node,names[i]),names[i]
assert lib.connect_material_property(node,'',u.MaterialProperty.MP_EMISSIVE_COLOR)
# The game compiles the saved graph for its active shader platform.
assert u.EditorAssetLibrary.save_loaded_asset(mat)
u.log('Studio saved')
