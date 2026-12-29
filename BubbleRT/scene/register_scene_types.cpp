#include "register_scene_types.h"

#include "code_edit.h"
#include "containers.h"
#include "control.h"
#include "dock.h"
#include "input_event.h"
#include "ranges.h"
#include "resources.h"
#include "syntax_highlighter.h"
#include "text_edit.h"
#include "widget.h"
#include "widgets.h"
#include "window.h"

void register_scene_types() {
	ClassDB::register_class<Resource>();
	ClassDB::register_class<Texture2D>();
	ClassDB::register_class<Font>();
	ClassDB::register_class<StyleBox>();
	ClassDB::register_class<StyleBoxEmpty>();
	ClassDB::register_class<StyleBoxFlat>();
	ClassDB::register_class<StyleBoxTexture>();
	ClassDB::register_class<StyleBoxLine>();
	ClassDB::register_class<StyleBoxBarberPole>();
	ClassDB::register_class<Theme>();
	ClassDB::register_abstract_class<SyntaxHighlighter>();
	ClassDB::register_class<CodeHighlighter>();
	ClassDB::register_abstract_class<ThemeDB>();
	ClassDB::register_abstract_class<ResourceLoader>();
	ClassDB::register_abstract_class<InputEvent>();
	ClassDB::register_class<InputEventKey>();
	ClassDB::register_abstract_class<InputEventMouse>();
	ClassDB::register_class<InputEventMouseButton>();
	ClassDB::register_class<InputEventMouseMotion>();
	ClassDB::register_abstract_class<CanvasItem>();
	ClassDB::register_class<Control>();
	ClassDB::register_class<Container>();
	ClassDB::register_class<BoxContainer>();
	ClassDB::register_class<HBoxContainer>();
	ClassDB::register_class<VBoxContainer>();
	ClassDB::register_class<GridContainer>();
	ClassDB::register_class<MarginContainer>();
	ClassDB::register_class<CenterContainer>();
	ClassDB::register_class<PanelContainer>();
	ClassDB::register_class<FlowContainer>();
	ClassDB::register_class<HFlowContainer>();
	ClassDB::register_class<VFlowContainer>();
	ClassDB::register_class<SplitContainer>();
	ClassDB::register_class<HSplitContainer>();
	ClassDB::register_class<VSplitContainer>();
	ClassDB::register_class<ScrollContainer>();
	ClassDB::register_class<TabBar>();
	ClassDB::register_class<TabContainer>();
	ClassDB::register_class<Range>();
	ClassDB::register_abstract_class<ScrollBar>();
	ClassDB::register_class<HScrollBar>();
	ClassDB::register_class<VScrollBar>();
	ClassDB::register_abstract_class<Slider>();
	ClassDB::register_class<HSlider>();
	ClassDB::register_class<VSlider>();
	ClassDB::register_class<ProgressBar>();
	ClassDB::register_class<SpinBox>();
	ClassDB::register_abstract_class<TextField>();
	ClassDB::register_class<LineEdit>();
	ClassDB::register_class<TextEdit>();
	ClassDB::register_class<CodeEdit>();
	ClassDB::register_class<Window>();
	ClassDB::register_class<Popup>();
	ClassDB::register_class<PopupPanel>();
	ClassDB::register_class<Panel>();
	ClassDB::register_class<ColorRect>();
	ClassDB::register_class<TextureRect>();
	ClassDB::register_class<Label>();
	ClassDB::register_abstract_class<Separator>();
	ClassDB::register_class<HSeparator>();
	ClassDB::register_class<VSeparator>();
	ClassDB::register_class<ButtonGroup>();
	ClassDB::register_class<BaseButton>();
	ClassDB::register_class<Button>();
	ClassDB::register_class<CheckBox>();
	ClassDB::register_class<CheckButton>();
	ClassDB::register_class<PopupMenu>();
	ClassDB::register_class<MenuButton>();
	ClassDB::register_class<OptionButton>();
	ClassDB::register_class<ItemList>();
	ClassDB::register_class<ToolWindow>();
	ClassDB::register_class<DockContainer>();
	ClassDB::register_class<Widget>();
}

void unregister_scene_types() {
	ThemeDB::cleanup();
	ResourceLoader::cleanup();
}
