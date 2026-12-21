import type { ContentDocument, ContentNode } from "@shared/models";
export function contentText(document: ContentDocument): string {
  function node(value: ContentNode): string {
    if ("children" in value) return value.children.map(node).join("");
    if (value.type === "text" || value.type === "marked_text") return value.text;
    if (value.type === "ruby") return value.base;
    if (value.type === "line_break") return " ";
    return "";
  }
  return document.blocks.map(node).join(" ");
}