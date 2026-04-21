package com.farsight.animationdemo;

import android.app.Activity;
import android.os.Bundle;
import android.view.View;
import android.view.View.OnClickListener;
import android.view.animation.AlphaAnimation;
import android.view.animation.Animation;
import android.view.animation.AnimationUtils;
import android.view.animation.RotateAnimation;
import android.view.animation.ScaleAnimation;
import android.view.animation.TranslateAnimation;
import android.widget.Button;
import android.widget.ImageView;
import android.widget.TextView;

public class AnimCodeActivity extends Activity implements OnClickListener{
	Button btn_alpha;
	Button btn_scale;
	Button btn_translate;
	Button btn_rotate;
	ImageView iv;
	Animation anim;
	TextView tv;
	@Override
	protected void onCreate(Bundle savedInstanceState) {
		// TODO Auto-generated method stub
		super.onCreate(savedInstanceState);
		setContentView(R.layout.activity_anim_demo);
		tv = (TextView) findViewById(R.id.tv);
		tv.setText("AnimationDemo--JavaCode");
		btn_alpha = (Button) findViewById(R.id.alpha);
		btn_scale = (Button) findViewById(R.id.scale);
		btn_translate = (Button) findViewById(R.id.translate);
		btn_rotate = (Button) findViewById(R.id.rotate);
		iv = (ImageView) findViewById(R.id.iv);
		btn_alpha.setOnClickListener(this);
		btn_scale.setOnClickListener(this);
		btn_translate.setOnClickListener(this);
		btn_rotate.setOnClickListener(this);
		iv.setOnClickListener(this);
	}

	@Override
	public void onClick(View v) {
		// TODO Auto-generated method stub
		switch(v.getId()){
		case R.id.alpha:
			anim = new AlphaAnimation(0.1f,1.0f);
			anim.setDuration(1000);
			iv.startAnimation(anim);
			break;
		case R.id.scale:
			/*说明: 前四种属性值 
					0.0表示收缩到没有
					1.0表示正常无伸缩
					值小于1.0表示收缩
					值大于1.0表示放大*/
			anim = new ScaleAnimation(0.0f, 1.4f, 0.0f, 1.4f
									,Animation.RELATIVE_TO_SELF, 0.5f
									,Animation.RELATIVE_TO_SELF, 0.5f);
			anim.setDuration(1000);
			iv.startAnimation(anim);
			break;
		case R.id.translate:
			anim = new TranslateAnimation(0, 300, 0, 0);
			anim.setDuration(1000);
			iv.startAnimation(anim);
			break;
		case R.id.rotate:
			anim = new RotateAnimation(0.0f, +350.0f
									   ,Animation.RELATIVE_TO_SELF,0.5f
									   ,Animation.RELATIVE_TO_SELF, 0.5f);
			anim.setDuration(1000);
			iv.startAnimation(anim);
			break;
		case R.id.iv:
			
			break;
		}
	}
	
	
}
