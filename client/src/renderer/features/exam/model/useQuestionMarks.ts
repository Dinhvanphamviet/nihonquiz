import { useState } from "react";

/** Dấu đánh dấu để xem lại trên màn hình thi hiện tại. Đáp án đã lưu giữ nguyên. */
export function useQuestionMarks(examId:string){
  const [state,setState]=useState<{examId:string;positions:number[]}>({examId,positions:[]});
  const marked=state.examId===examId?state.positions:[];
  function toggle(position:number){
    setState(previous=>{
      const positions=previous.examId===examId?previous.positions:[];
      return {examId,positions:positions.includes(position)?positions.filter(p=>p!==position):[...positions,position]};
    });
  }
  return {marked,toggle};
}
