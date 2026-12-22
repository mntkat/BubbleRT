// widget.h - Widget, a Control whose children are written in BXML, BubbleRT's markup for user
// interfaces (as libsunaba's Widget and its SUML):
//
//   <bxml fullscreen="true" name="counter">
//     <body>
//       <VBoxContainer layoutPreset="center" separation="8">
//         <Label name="count" text="0"/>
//         <Button name="add" text="Click me!"/>
//       </VBoxContainer>
//     </body>
//   </bxml>
//
// An element is a class of nodes, and its attributes are the node's properties in camelCase.
// The README lists the attributes that are not properties.
#ifndef FZ_WIDGET_H
#define FZ_WIDGET_H

#include "control.h"

struct BxmlElement;

class Widget : public Control {
	FZCLASS(Widget, Control)
	std::vector<ObjectID> built; // What the markup made, to replace when there is new markup.
	bool keep_children;
	String src, error;

protected:
	static void _bind_methods();

public:
	Widget() :
			keep_children(false) {}
	// Replaces the children (or adds to them, with keep_children) with those of a BXML file.
	// On an error nothing changes, and get_error() says what and where.
	bool load(const String &p_path);
	// p_path is where the markup came from: relative paths in it start there.
	bool parse_markup(const String &p_markup, const String &p_path = String());
	String get_error() const { return error; }
	UI_FIELD_BOOL(keep_children, )
	void set_src(const String &p_path) { load(p_path); }
	String get_src() const { return src; }
};

#endif
